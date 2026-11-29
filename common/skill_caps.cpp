/*	EQEmu: EQEmulator

	Copyright (C) 2001-2026 EQEmu Development Team

	This program is free software; you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation; either version 3 of the License, or
	(at your option) any later version.

	This program is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with this program. If not, see <http://www.gnu.org/licenses/>.
*/
#include "skill_caps.h"

#include "common/eqemu_logsys.h"
#include "common/ipc_mutex.h"
#include "common/memory_mapped_file.h"
#include "common/path_manager.h"
#include "common/repositories/skill_caps_repository.h"
#include "common/strings.h"
#include "common/timer.h"

#include <cstring>

SkillCaps::~SkillCaps()
{
	delete m_mmf;
}

// cache the skill cap max level in the database
std::map<uint8_t, int32_t> skill_max_level = {};

uint8 skill_cap_max_level = (
	RuleI(Character, SkillCapMaxLevel) > 0 ?
		RuleI(Character, SkillCapMaxLevel) :
		RuleI(Character, MaxLevel)
);

SkillCaps *SkillCaps::SetContentDatabase(Database *db)
{
	m_content_database = db;

	return this;
}

int32_t SkillCaps::GetSkillCapMaxLevel(uint8 class_id, EQ::skills::SkillType skill_id)
{
	// pull the max value defined in the database if it exists
	auto it = skill_max_level.find((class_id * 1000000) + skill_id);
	if (it != skill_max_level.end()) {
		return it->second;
	}

	return skill_cap_max_level;
}

size_t SkillCaps::Slot(uint8 class_id, uint8 level, uint16 skill_id) const
{
	return (static_cast<size_t>(class_id - 1) * k_levels + level) * m_skill_count + skill_id;
}

bool SkillCaps::Present(uint8 class_id, uint8 level, uint16 skill_id) const
{
	if (!m_table_ready || !m_present || class_id < 1 || class_id > k_classes || level >= k_levels || skill_id >= m_skill_count) {
		return false;
	}
	const size_t slot = Slot(class_id, level, skill_id);
	return (m_present[slot >> 3] & static_cast<uint8>(1u << (slot & 7))) != 0;
}

uint32 SkillCaps::CapAt(uint8 class_id, uint8 level, uint16 skill_id) const
{
	if (!Present(class_id, level, skill_id)) {
		return 0;
	}
	return m_caps[Slot(class_id, level, skill_id)];
}

void SkillCaps::NoteMaxLevel(uint8 class_id, uint8 skill_id, uint8 level)
{
	// Same rules as the old std::map load. The first row for a class/skill is
	// stored as-is. A later row raises the max, then clamps to the rule. A
	// single row above the rule stays above it.
	const int max_level_key = (class_id * 1000000) + skill_id;
	auto it = skill_max_level.find(max_level_key);
	if (it != skill_max_level.end()) {
		if (level > it->second) {
			it->second = level;
		}
		if (it->second > skill_cap_max_level) {
			it->second = skill_cap_max_level;
		}
	} else {
		skill_max_level[max_level_key] = level;
	}
}

void SkillCaps::AllocateOwned(uint32 skill_count)
{
	delete m_mmf;
	m_mmf = nullptr;
	m_skill_count = skill_count;
	const size_t slots = static_cast<size_t>(k_classes) * k_levels * skill_count;
	m_owned_caps.assign(slots, 0);
	m_owned_present.assign((slots + 7) / 8, 0);
	m_caps = m_owned_caps.data();
	m_present = m_owned_present.data();
	m_table_ready = true;
}

void SkillCaps::ClearTableValues()
{
	if (!m_caps || !m_present || m_skill_count == 0) {
		return;
	}
	const size_t slots = static_cast<size_t>(k_classes) * k_levels * m_skill_count;
	std::memset(m_caps, 0, slots * sizeof(uint32));
	std::memset(m_present, 0, (slots + 7) / 8);
}

void SkillCaps::ApplyRecord(const SkillCapsRepository::SkillCaps &e)
{
	if (
		e.level < 1 ||
		!IsPlayerClass(e.class_id) ||
		e.class_id < 1 ||
		e.class_id > k_classes ||
		e.level >= k_levels ||
		static_cast<EQ::skills::SkillType>(e.skill_id) >= EQ::skills::SkillCount
	) {
		return;
	}

	const size_t slot = Slot(e.class_id, e.level, e.skill_id);
	m_caps[slot] = e.cap;
	m_present[slot >> 3] = static_cast<uint8>(m_present[slot >> 3] | static_cast<uint8>(1u << (slot & 7)));
	NoteMaxLevel(e.class_id, e.skill_id, e.level);
}

void SkillCaps::LoadFromRecords(const std::vector<SkillCapsRepository::SkillCaps> &rows)
{
	AllocateOwned(static_cast<uint32>(EQ::skills::SkillCount));
	ClearTableValues();
	for (const auto &e : rows) {
		ApplyRecord(e);
	}
}

void SkillCaps::ResetForEquivalenceTest()
{
	delete m_mmf;
	m_mmf = nullptr;
	m_owned_caps.clear();
	m_owned_present.clear();
	m_caps = nullptr;
	m_present = nullptr;
	m_skill_count = 0;
	m_table_ready = false;
	skill_max_level.clear();
}

SkillCapsRepository::SkillCaps SkillCaps::GetSkillCap(uint8 class_id, EQ::skills::SkillType skill_id, uint8 level)
{
	if (!IsPlayerClass(class_id) || static_cast<uint32>(skill_id) > EQ::skills::HIGHEST_SKILL + 1) {
		return SkillCapsRepository::NewEntity();
	}

	const uint8 max_level = static_cast<uint8>(GetSkillCapMaxLevel(class_id, skill_id));
	if (level > max_level) {
		level = max_level;
	}

	if (!Present(class_id, level, static_cast<uint16>(skill_id))) {
		return SkillCapsRepository::NewEntity();
	}

	auto e = SkillCapsRepository::NewEntity();
	e.class_id = class_id;
	e.skill_id = static_cast<uint8>(skill_id);
	e.level = level;
	e.cap = CapAt(class_id, level, static_cast<uint16>(skill_id));
	// skill_caps.class_ is 0 on ProjectEQ. Callers read .cap.
	e.class_ = 0;
	return e;
}

uint8 SkillCaps::GetSkillTrainLevel(uint8 class_id, EQ::skills::SkillType skill_id, uint8 level)
{
	if (
		!IsPlayerClass(class_id) ||
		class_id > Class::PLAYER_CLASS_COUNT ||
		static_cast<uint32>(skill_id) > (EQ::skills::HIGHEST_SKILL + 1)
		) {
		return 0;
	}

	// The lookup key is built once, from the requested level, and does not
	// change as current_level advances. The first hit therefore returns 1.
	const uint8 max_level = level > skill_cap_max_level ? level : skill_cap_max_level;
	for (uint8 current_level = 1; current_level <= max_level; current_level++) {
		if (Present(class_id, level, static_cast<uint16>(skill_id))) {
			return current_level;
		}
	}

	return 0;
}

bool SkillCaps::SaveSharedMemory(Database &db, const std::string &directory)
{
	return SaveSharedMemory(SkillCapsRepository::All(db), directory);
}

std::vector<uint8> SkillCaps::BuildImage(const std::vector<SkillCapsRepository::SkillCaps> &rows)
{
	const uint32 skill_count = static_cast<uint32>(EQ::skills::SkillCount);
	const uint32 slot_count = k_classes * k_levels * skill_count;
	const size_t present_bytes = (static_cast<size_t>(slot_count) + 7) / 8;
	const size_t bytes = sizeof(FileHeader) + static_cast<size_t>(slot_count) * sizeof(uint32) + present_bytes;
	std::vector<uint8> image(bytes, 0);
	auto *header = reinterpret_cast<FileHeader *>(image.data());
	header->magic = k_magic;
	header->version = k_version;
	header->class_count = k_classes;
	header->level_count = k_levels;
	header->skill_count = skill_count;
	header->slot_count = slot_count;
	auto *caps = reinterpret_cast<uint32 *>(header + 1);
	auto *present = reinterpret_cast<uint8 *>(caps + slot_count);
	for (const auto &e : rows) {
		if (
			e.level < 1 ||
			!IsPlayerClass(e.class_id) ||
			e.class_id < 1 ||
			e.class_id > k_classes ||
			e.level >= k_levels ||
			static_cast<EQ::skills::SkillType>(e.skill_id) >= EQ::skills::SkillCount
		) {
			continue;
		}
		const size_t slot = (static_cast<size_t>(e.class_id - 1) * k_levels + e.level) * skill_count + e.skill_id;
		caps[slot] = e.cap;
		present[slot >> 3] = static_cast<uint8>(present[slot >> 3] | static_cast<uint8>(1u << (slot & 7)));
	}
	return image;
}

bool SkillCaps::LoadFromBytes(const uint8 *data, size_t bytes)
{
	if (!data || bytes < sizeof(FileHeader)) {
		return false;
	}
	const auto *header = reinterpret_cast<const FileHeader *>(data);
	if (
		header->magic != k_magic ||
		header->version != k_version ||
		header->class_count != k_classes ||
		header->level_count != k_levels ||
		header->skill_count != static_cast<uint32>(EQ::skills::SkillCount) ||
		header->slot_count != k_classes * k_levels * header->skill_count
	) {
		return false;
	}
	const size_t present_bytes = (static_cast<size_t>(header->slot_count) + 7) / 8;
	const size_t need = sizeof(FileHeader) + static_cast<size_t>(header->slot_count) * sizeof(uint32) + present_bytes;
	if (bytes < need) {
		return false;
	}
	delete m_mmf;
	m_mmf = nullptr;
	m_skill_count = header->skill_count;
	m_owned_caps.assign(header->slot_count, 0);
	m_owned_present.assign(present_bytes, 0);
	const auto *caps = reinterpret_cast<const uint32 *>(header + 1);
	const auto *present = reinterpret_cast<const uint8 *>(caps + header->slot_count);
	std::memcpy(m_owned_caps.data(), caps, static_cast<size_t>(header->slot_count) * sizeof(uint32));
	std::memcpy(m_owned_present.data(), present, present_bytes);
	m_caps = m_owned_caps.data();
	m_present = m_owned_present.data();
	m_table_ready = true;
	for (uint8 class_id = 1; class_id <= k_classes; ++class_id) {
		for (uint16 skill_id = 0; skill_id < m_skill_count; ++skill_id) {
			for (uint16 level = 1; level < k_levels; ++level) {
				if (Present(class_id, static_cast<uint8>(level), skill_id)) {
					NoteMaxLevel(class_id, static_cast<uint8>(skill_id), static_cast<uint8>(level));
				}
			}
		}
	}
	return true;
}

bool SkillCaps::SaveSharedMemory(const std::vector<SkillCapsRepository::SkillCaps> &rows, const std::string &directory)
{
	const auto image = BuildImage(rows);
	EQ::IPCMutex mutex("skill_caps");
	mutex.Lock();
	std::string file_name = directory;
	if (!file_name.empty() && file_name.back() != '/') {
		file_name.push_back('/');
	}
	file_name += "skill_caps";
	EQ::MemoryMappedFile mmf(file_name, static_cast<uint32>(image.size()));
	mmf.ZeroFile();
	std::memcpy(mmf.Get(), image.data(), image.size());
	mutex.Unlock();
	LogInfo("Wrote skill caps shared memory ({} bytes)", image.size());
	return true;
}

bool SkillCaps::LoadSharedMemory(const std::string &directory)
{
	std::string file_name = directory;
	if (!file_name.empty() && file_name.back() != '/') {
		file_name.push_back('/');
	}
	file_name += "skill_caps";

	try {
		EQ::IPCMutex mutex("skill_caps");
		mutex.Lock();
		auto mmf = std::make_unique<EQ::MemoryMappedFile>(file_name);
		if (mmf->Size() < sizeof(FileHeader)) {
			mutex.Unlock();
			return false;
		}
		const auto *header = static_cast<const FileHeader *>(mmf->Get());
		if (
			header->magic != k_magic ||
			header->version != k_version ||
			header->class_count != k_classes ||
			header->level_count != k_levels ||
			header->skill_count != static_cast<uint32>(EQ::skills::SkillCount) ||
			header->slot_count != k_classes * k_levels * header->skill_count
		) {
			mutex.Unlock();
			return false;
		}
		const size_t present_bytes = (static_cast<size_t>(header->slot_count) + 7) / 8;
		const size_t need = sizeof(FileHeader) + static_cast<size_t>(header->slot_count) * sizeof(uint32) + present_bytes;
		if (mmf->Size() < need) {
			mutex.Unlock();
			return false;
		}
		delete m_mmf;
		m_mmf = mmf.release();
		m_owned_caps.clear();
		m_owned_present.clear();
		m_skill_count = header->skill_count;
		auto *caps = reinterpret_cast<uint32 *>(static_cast<FileHeader *>(m_mmf->Get()) + 1);
		m_caps = caps;
		m_present = reinterpret_cast<uint8 *>(caps + header->slot_count);
		m_table_ready = true;
		mutex.Unlock();
	} catch (const std::exception &) {
		return false;
	}

	for (uint8 class_id = 1; class_id <= k_classes; ++class_id) {
		for (uint16 skill_id = 0; skill_id < m_skill_count; ++skill_id) {
			for (uint16 level = 1; level < k_levels; ++level) {
				if (Present(class_id, static_cast<uint8>(level), skill_id)) {
					NoteMaxLevel(class_id, static_cast<uint8>(skill_id), static_cast<uint8>(level));
				}
			}
		}
	}
	return true;
}

void SkillCaps::LoadSkillCaps()
{
	const std::string directory = PathManager::Instance()->GetSharedMemoryPath();
	if (LoadSharedMemory(directory)) {
		LogInfo("Loaded skill caps via shared memory");
		return;
	}

	if (!m_content_database) {
		return;
	}

	const auto &l = SkillCapsRepository::All(*m_content_database);
	LoadFromRecords(l);
	LogInfo(
		"Loaded [{}] Skill Cap Entr{}",
		l.size(),
		l.size() != 1 ? "ies" : "y"
	);
}

void SkillCaps::ReloadSkillCaps()
{
	// An explicit reload reads the database so an edit is visible without
	// regenerating the shared-memory file. Max levels are not lowered, matching
	// the previous map, which was cleared while skill_max_level was not.
	if (!m_content_database) {
		return;
	}
	LoadFromRecords(SkillCapsRepository::All(*m_content_database));
}
