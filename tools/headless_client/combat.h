#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct CombatConfig {
	bool enabled = false;
	float radius = 400.0f;
	int max_kills = 3;
	int duration_sec = 20;
	float melee_range = 14.0f;
	float walk_step = 15.0f;
	int max_level_delta = 8;
};

struct CombatSpawn {
	uint16_t id = 0;
	std::string name;
	uint8_t npc = 0; // 0 player, 1 npc, 2 pc corpse, 3 npc corpse
	uint8_t class_id = 0;
	uint8_t bodytype = 0;
	uint8_t level = 0;
	uint8_t hp_pct = 100;
	uint8_t invis = 0;
	uint32_t pet_owner = 0;
	uint8_t is_pet = 0;
	float x = 0;
	float y = 0;
	float z = 0;
	bool dead = false;
};

struct CombatStats {
	int npcs_engaged = 0;
	int kills = 0;
	uint64_t damage_dealt = 0;
	uint32_t xp_start = 0;
	uint32_t xp_end = 0;
	uint32_t xp_bar_start = 0;
	uint32_t xp_bar_end = 0;
	bool have_xp_start = false;
	bool have_xp_end = false;
	bool have_xp_bar_start = false;
	bool have_xp_bar_end = false;
	bool died = false;
	bool anticheat_triggered = false;
	std::vector<std::string> anticheat_events;
	std::vector<std::string> engaged_names;
};

enum class CombatPhase {
	Idle,
	Seeking,
	Walking,
	Engaging,
	Fighting,
	Dead,
	Finished
};

struct CombatIntent {
	CombatPhase phase = CombatPhase::Idle;
	bool moving = false;
	float dest_x = 0;
	float dest_y = 0;
	float dest_z = 0;
	float heading = 0;
	bool send_target = false;
	bool send_consider = false;
	bool send_auto_attack_on = false;
	bool send_auto_attack_off = false;
	bool send_death_ack = false;
	bool finished = false;
	uint16_t target_id = 0;
};

// Target selection and melee state for the headless client.
// Packet I/O stays in HeadlessBot; this class only decides the next action.
class CombatController {
public:
	explicit CombatController(CombatConfig cfg);

	void Start();
	void UpsertSpawn(const CombatSpawn &spawn);
	void RemoveSpawn(uint16_t id);
	void UpdateSpawnPosition(uint16_t id, float x, float y, float z);
	void MarkDead(uint16_t id);
	void SetSelf(uint16_t id, uint8_t level, float x, float y, float z);
	void SetSelfPosition(float x, float y, float z);
	void NoteDamage(uint16_t source, uint16_t target, uint32_t damage);
	void NoteDeath(uint32_t spawn_id, uint32_t killer_id);
	void NoteOwnDeath();
	void NoteXp(uint32_t exp);
	void NoteXpBar(uint32_t bar);
	void NoteText(const std::string &text);

	CombatIntent Tick(double elapsed_sec);

	const CombatStats &Stats() const { return m_stats; }
	const CombatConfig &Config() const { return m_cfg; }
	CombatPhase Phase() const { return m_phase; }
	uint16_t TargetId() const { return m_target_id; }
	uint16_t SelfId() const { return m_self_id; }
	const CombatSpawn *Find(uint16_t id) const;

	static bool IsServiceClass(uint8_t class_id);
	static bool IsAttackable(const CombatSpawn &spawn, uint16_t self_id, uint8_t self_level, int max_level_delta);
	static float Distance(float x1, float y1, float x2, float y2);
	static float HeadingTo(float from_x, float from_y, float to_x, float to_y);
	static bool LooksLikeAntiCheat(const std::string &text);
	static const char *PhaseName(CombatPhase phase);

private:
	const CombatSpawn *PickNearest() const;
	void ClearTarget(bool attack_off);
	void Finish();

	CombatConfig m_cfg;
	CombatStats m_stats;
	CombatPhase m_phase = CombatPhase::Idle;
	std::unordered_map<uint16_t, CombatSpawn> m_spawns;
	std::unordered_set<uint16_t> m_engaged;
	std::unordered_set<uint16_t> m_counted_kills;
	uint16_t m_self_id = 0;
	uint8_t m_self_level = 1;
	float m_x = 0;
	float m_y = 0;
	float m_z = 0;
	uint16_t m_target_id = 0;
	bool m_started = false;
	bool m_sent_target = false;
	bool m_sent_consider = false;
	bool m_sent_attack = false;
	bool m_need_attack_off = false;
};
