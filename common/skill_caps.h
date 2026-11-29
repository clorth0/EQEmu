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
#pragma once

#include "common/classes.h"
#include "common/repositories/skill_caps_repository.h"
#include "common/skills.h"
#include "common/types.h"

#include <vector>

class Database;

namespace EQ {
	class MemoryMappedFile;
}

class SkillCaps {
public:
	SkillCapsRepository::SkillCaps GetSkillCap(uint8 class_id, EQ::skills::SkillType skill_id, uint8 level);
	uint8 GetSkillTrainLevel(uint8 class_id, EQ::skills::SkillType skill_id, uint8 level);
	void LoadSkillCaps();
	void ReloadSkillCaps();
	static int32_t GetSkillCapMaxLevel(uint8 class_id, EQ::skills::SkillType skill_id);

	// Writes the flat table shared_memory produces. Zone and world map that
	// file instead of selecting every skill_caps row at boot.
	static bool SaveSharedMemory(const std::vector<SkillCapsRepository::SkillCaps> &rows, const std::string &directory);
	static bool SaveSharedMemory(Database &db, const std::string &directory);

	void LoadFromRecords(const std::vector<SkillCapsRepository::SkillCaps> &rows);
	static std::vector<uint8> BuildImage(const std::vector<SkillCapsRepository::SkillCaps> &rows);
	bool LoadFromBytes(const uint8 *data, size_t bytes);
	bool LoadSharedMemory(const std::string &directory);
	// Drops the table and the max-level cache so a test can compare two loads.
	void ResetForEquivalenceTest();

	SkillCaps *SetContentDatabase(Database *db);
	~SkillCaps();

	static SkillCaps* Instance()
	{
		static SkillCaps instance;
		return &instance;
	}
private:
	static constexpr uint32 k_magic = 0x534B4350; // 'SKCP'
	static constexpr uint32 k_version = 1;
	static constexpr uint32 k_classes = 16;
	static constexpr uint32 k_levels = 256;

	struct FileHeader {
		uint32 magic;
		uint32 version;
		uint32 class_count;
		uint32 level_count;
		uint32 skill_count;
		uint32 slot_count;
	};

	void AllocateOwned(uint32 skill_count);
	void ClearTableValues();
	void ApplyRecord(const SkillCapsRepository::SkillCaps &e);
	void NoteMaxLevel(uint8 class_id, uint8 skill_id, uint8 level);
	bool Present(uint8 class_id, uint8 level, uint16 skill_id) const;
	uint32 CapAt(uint8 class_id, uint8 level, uint16 skill_id) const;
	size_t Slot(uint8 class_id, uint8 level, uint16 skill_id) const;

	Database *m_content_database{};
	EQ::MemoryMappedFile *m_mmf = nullptr;
	std::vector<uint32> m_owned_caps;
	std::vector<uint8> m_owned_present;
	uint32 *m_caps = nullptr;
	uint8 *m_present = nullptr;
	uint32 m_skill_count = 0;
	bool m_table_ready = false;
};
