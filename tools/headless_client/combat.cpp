#include "combat.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace {

std::string Lower(std::string s)
{
	for (char &c : s) {
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}
	return s;
}

bool ContainsInsensitive(const std::string &hay, const char *needle)
{
	return Lower(hay).find(needle) != std::string::npos;
}

} // namespace

CombatController::CombatController(CombatConfig cfg)
	: m_cfg(std::move(cfg))
{
	if (m_cfg.radius <= 0) {
		m_cfg.radius = 400.0f;
	}
	if (m_cfg.max_kills <= 0) {
		m_cfg.max_kills = 3;
	}
	if (m_cfg.duration_sec <= 0) {
		m_cfg.duration_sec = 20;
	}
	if (m_cfg.melee_range <= 0) {
		m_cfg.melee_range = 14.0f;
	}
	if (m_cfg.walk_step <= 0) {
		m_cfg.walk_step = 15.0f;
	}
}

void CombatController::Start()
{
	m_started = true;
	m_phase = CombatPhase::Seeking;
}

void CombatController::UpsertSpawn(const CombatSpawn &spawn)
{
	if (spawn.id == 0) {
		return;
	}
	m_spawns[spawn.id] = spawn;
}

void CombatController::RemoveSpawn(uint16_t id)
{
	m_spawns.erase(id);
	if (m_target_id == id) {
		ClearTarget(true);
		if (m_phase != CombatPhase::Dead && m_phase != CombatPhase::Finished) {
			m_phase = CombatPhase::Seeking;
		}
	}
}

void CombatController::UpdateSpawnPosition(uint16_t id, float x, float y, float z)
{
	auto it = m_spawns.find(id);
	if (it == m_spawns.end()) {
		return;
	}
	it->second.x = x;
	it->second.y = y;
	it->second.z = z;
}

void CombatController::MarkDead(uint16_t id)
{
	auto it = m_spawns.find(id);
	if (it != m_spawns.end()) {
		it->second.dead = true;
		it->second.hp_pct = 0;
	}
	if (m_target_id == id) {
		ClearTarget(true);
		if (m_phase != CombatPhase::Dead && m_phase != CombatPhase::Finished) {
			m_phase = CombatPhase::Seeking;
		}
	}
}

void CombatController::SetSelf(uint16_t id, uint8_t level, float x, float y, float z)
{
	m_self_id = id;
	if (level > 0) {
		m_self_level = level;
	}
	m_x = x;
	m_y = y;
	m_z = z;
}

void CombatController::SetSelfPosition(float x, float y, float z)
{
	m_x = x;
	m_y = y;
	m_z = z;
}

void CombatController::NoteDamage(uint16_t source, uint16_t target, uint32_t damage)
{
	if (m_self_id != 0 && source == m_self_id && target != m_self_id) {
		m_stats.damage_dealt += damage;
	}
}

void CombatController::NoteDeath(uint32_t spawn_id, uint32_t killer_id)
{
	if (m_self_id != 0 && spawn_id == m_self_id) {
		NoteOwnDeath();
		return;
	}
	const bool ours = (m_self_id != 0 && killer_id == m_self_id)
		|| (m_target_id != 0 && spawn_id == m_target_id);
	if (ours && spawn_id != 0 && spawn_id <= 0xffff
		&& m_counted_kills.insert(static_cast<uint16_t>(spawn_id)).second) {
		++m_stats.kills;
	}
	if (spawn_id <= 0xffff) {
		MarkDead(static_cast<uint16_t>(spawn_id));
	}
}

void CombatController::NoteOwnDeath()
{
	if (m_stats.died) {
		return;
	}
	m_stats.died = true;
	m_phase = CombatPhase::Dead;
	m_need_attack_off = m_sent_attack;
	m_sent_attack = false;
}

void CombatController::NoteXp(uint32_t exp)
{
	if (!m_stats.have_xp_start) {
		m_stats.xp_start = exp;
		m_stats.have_xp_start = true;
	}
	m_stats.xp_end = exp;
	m_stats.have_xp_end = true;
}

void CombatController::NoteXpBar(uint32_t bar)
{
	if (!m_stats.have_xp_bar_start) {
		m_stats.xp_bar_start = bar;
		m_stats.have_xp_bar_start = true;
	}
	m_stats.xp_bar_end = bar;
	m_stats.have_xp_bar_end = true;
}

void CombatController::NoteText(const std::string &text)
{
	if (!LooksLikeAntiCheat(text)) {
		return;
	}
	m_stats.anticheat_triggered = true;
	m_stats.anticheat_events.push_back(text);
}

const CombatSpawn *CombatController::Find(uint16_t id) const
{
	auto it = m_spawns.find(id);
	return it == m_spawns.end() ? nullptr : &it->second;
}

bool CombatController::IsServiceClass(uint8_t class_id)
{
	if (class_id >= 20 && class_id <= 35) {
		return true; // guildmasters
	}
	switch (class_id) {
	case 40: // banker
	case 41: // merchant
	case 59:
	case 60:
	case 61:
	case 62:
	case 63:
	case 64:
	case 66:
	case 67:
	case 68:
	case 69:
	case 70:
	case 71:
		return true;
	default:
		return false;
	}
}

bool CombatController::IsAttackable(const CombatSpawn &spawn, uint16_t self_id, uint8_t self_level, int max_level_delta)
{
	if (spawn.id == 0 || spawn.id == self_id) {
		return false;
	}
	if (spawn.npc != 1 || spawn.dead || spawn.hp_pct == 0) {
		return false;
	}
	if (spawn.invis != 0 || spawn.is_pet != 0 || spawn.pet_owner != 0) {
		return false;
	}
	if (spawn.bodytype == 11 || spawn.bodytype == 60 || spawn.bodytype == 66) {
		return false;
	}
	if (IsServiceClass(spawn.class_id)) {
		return false;
	}
	if (ContainsInsensitive(spawn.name, "guard")
		|| ContainsInsensitive(spawn.name, "banker")
		|| ContainsInsensitive(spawn.name, "merchant")) {
		return false;
	}
	if (self_level > 0 && spawn.level > 0 && max_level_delta >= 0
		&& spawn.level > static_cast<uint8_t>(self_level + max_level_delta)) {
		return false;
	}
	return true;
}

float CombatController::Distance(float x1, float y1, float x2, float y2)
{
	const float dx = x2 - x1;
	const float dy = y2 - y1;
	return std::sqrt(dx * dx + dy * dy);
}

float CombatController::HeadingTo(float from_x, float from_y, float to_x, float to_y)
{
	float x_diff = std::fabs(from_x - to_x);
	float y_diff = std::fabs(from_y - to_y);
	if (y_diff < 0.0000009999999974752427f) {
		y_diff = 0.0000009999999974752427f;
	}
	const float angle = std::atan2(x_diff, y_diff) * 180.0f * 0.3183099014828645f;
	if (from_y >= to_y) {
		if (to_x >= from_x) {
			return (90.0f - angle + 90.0f) * 511.5f * 0.0027777778f;
		}
		if (to_x <= from_x) {
			return (angle + 180.0f) * 511.5f * 0.0027777778f;
		}
	}
	if (from_y > to_y || to_x > from_x) {
		return angle * 511.5f * 0.0027777778f;
	}
	return (90.0f - angle + 270.0f) * 511.5f * 0.0027777778f;
}

bool CombatController::LooksLikeAntiCheat(const std::string &text)
{
	return ContainsInsensitive(text, "mqwarp")
		|| ContainsInsensitive(text, "mqghost")
		|| ContainsInsensitive(text, "mqzone")
		|| ContainsInsensitive(text, "mqgate")
		|| ContainsInsensitive(text, "cheatdetected")
		|| ContainsInsensitive(text, "cheat detected");
}

const char *CombatController::PhaseName(CombatPhase phase)
{
	switch (phase) {
	case CombatPhase::Idle:
		return "idle";
	case CombatPhase::Seeking:
		return "seeking";
	case CombatPhase::Walking:
		return "walking";
	case CombatPhase::Engaging:
		return "engaging";
	case CombatPhase::Fighting:
		return "fighting";
	case CombatPhase::Dead:
		return "dead";
	case CombatPhase::Finished:
		return "finished";
	}
	return "unknown";
}

const CombatSpawn *CombatController::PickNearest() const
{
	const CombatSpawn *best = nullptr;
	float best_dist = 0;
	for (const auto &entry : m_spawns) {
		const CombatSpawn &sp = entry.second;
		if (!IsAttackable(sp, m_self_id, m_self_level, m_cfg.max_level_delta)) {
			continue;
		}
		const float dist = Distance(m_x, m_y, sp.x, sp.y);
		if (dist > m_cfg.radius) {
			continue;
		}
		if (!best || dist < best_dist) {
			best = &sp;
			best_dist = dist;
		}
	}
	return best;
}

void CombatController::ClearTarget(bool attack_off)
{
	if (attack_off && m_sent_attack) {
		m_need_attack_off = true;
	}
	m_target_id = 0;
	m_sent_target = false;
	m_sent_consider = false;
	m_sent_attack = false;
}

void CombatController::Finish()
{
	if (m_sent_attack) {
		m_need_attack_off = true;
		m_sent_attack = false;
	}
	m_phase = CombatPhase::Finished;
}

CombatIntent CombatController::Tick(double elapsed_sec)
{
	CombatIntent out;
	out.phase = m_phase;
	out.heading = 0;
	out.target_id = m_target_id;

	if (!m_started || !m_cfg.enabled) {
		return out;
	}

	if (m_phase == CombatPhase::Dead) {
		out.phase = CombatPhase::Dead;
		out.send_death_ack = true;
		out.send_auto_attack_off = m_need_attack_off;
		m_need_attack_off = false;
		out.finished = true;
		m_phase = CombatPhase::Finished;
		out.phase = CombatPhase::Finished;
		return out;
	}

	if (m_phase == CombatPhase::Finished) {
		out.finished = true;
		out.send_auto_attack_off = m_need_attack_off;
		m_need_attack_off = false;
		return out;
	}

	if (elapsed_sec >= m_cfg.duration_sec || m_stats.kills >= m_cfg.max_kills) {
		Finish();
		out.phase = CombatPhase::Finished;
		out.finished = true;
		out.send_auto_attack_off = m_need_attack_off;
		m_need_attack_off = false;
		return out;
	}

	const CombatSpawn *target = m_target_id ? Find(m_target_id) : nullptr;
	if (target && (!IsAttackable(*target, m_self_id, m_self_level, m_cfg.max_level_delta)
			|| Distance(m_x, m_y, target->x, target->y) > m_cfg.radius * 1.5f)) {
		ClearTarget(true);
		target = nullptr;
	}

	if (!target) {
		target = PickNearest();
		if (!target) {
			m_phase = CombatPhase::Seeking;
			out.phase = m_phase;
			out.send_auto_attack_off = m_need_attack_off;
			m_need_attack_off = false;
			return out;
		}
		m_target_id = target->id;
		m_sent_target = false;
		m_sent_consider = false;
		m_sent_attack = false;
		if (m_engaged.insert(target->id).second) {
			++m_stats.npcs_engaged;
			m_stats.engaged_names.push_back(target->name);
		}
	}

	out.target_id = m_target_id;
	out.heading = HeadingTo(m_x, m_y, target->x, target->y);
	out.dest_x = target->x;
	out.dest_y = target->y;
	out.dest_z = target->z;

	const float dist = Distance(m_x, m_y, target->x, target->y);
	if (dist > m_cfg.melee_range) {
		m_phase = CombatPhase::Walking;
		out.phase = m_phase;
		out.moving = true;
		out.send_auto_attack_off = m_need_attack_off;
		m_need_attack_off = false;
		return out;
	}

	if (!m_sent_attack) {
		m_phase = CombatPhase::Engaging;
		out.phase = m_phase;
		if (!m_sent_target) {
			out.send_target = true;
			m_sent_target = true;
		}
		if (!m_sent_consider) {
			out.send_consider = true;
			m_sent_consider = true;
		}
		out.send_auto_attack_on = true;
		m_sent_attack = true;
		return out;
	}

	m_phase = CombatPhase::Fighting;
	out.phase = m_phase;
	return out;
}
