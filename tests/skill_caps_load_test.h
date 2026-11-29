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

#include "common/skill_caps.h"
#include "cppunit/cpptest.h"

// Proves the shared-memory table returns the same caps, train levels, and
// max levels as loading the same rows directly. Rows are deliberately not in
// level order, and include entries the loader must ignore.
class SkillCapsLoadTest : public Test::Suite {
public:
	SkillCapsLoadTest()
	{
		TEST_ADD(SkillCapsLoadTest::RecordsMatchSharedMemoryFile);
	}

private:
	struct Snapshot {
		uint32 cap_l1;
		uint32 cap_l2;
		uint32 cap_l75;
		uint32 cap_l105;
		uint32 cap_missing;
		uint32 cap_edge;
		uint8 train_hit;
		uint8 train_miss;
		int32 max_level;
	};

	static SkillCapsRepository::SkillCaps Row(uint8 class_id, uint8 skill_id, uint8 level, uint32 cap)
	{
		auto e = SkillCapsRepository::NewEntity();
		e.class_id = class_id;
		e.skill_id = skill_id;
		e.level = level;
		e.cap = cap;
		e.class_ = 0;
		return e;
	}

	static Snapshot Capture()
	{
		auto *caps = SkillCaps::Instance();
		Snapshot s{};
		s.cap_l1 = caps->GetSkillCap(1, static_cast<EQ::skills::SkillType>(0), 1).cap;
		s.cap_l2 = caps->GetSkillCap(1, static_cast<EQ::skills::SkillType>(0), 2).cap;
		s.cap_l75 = caps->GetSkillCap(1, static_cast<EQ::skills::SkillType>(0), 75).cap;
		s.cap_l105 = caps->GetSkillCap(1, static_cast<EQ::skills::SkillType>(0), 105).cap;
		s.cap_missing = caps->GetSkillCap(1, static_cast<EQ::skills::SkillType>(1), 1).cap;
		s.cap_edge = caps->GetSkillCap(16, EQ::skills::HIGHEST_SKILL, 10).cap;
		s.train_hit = caps->GetSkillTrainLevel(1, static_cast<EQ::skills::SkillType>(0), 2);
		s.train_miss = caps->GetSkillTrainLevel(1, static_cast<EQ::skills::SkillType>(1), 2);
		s.max_level = SkillCaps::GetSkillCapMaxLevel(1, static_cast<EQ::skills::SkillType>(0));
		return s;
	}

	void RecordsMatchSharedMemoryFile()
	{
		std::vector<SkillCapsRepository::SkillCaps> rows = {
			Row(1, 0, 105, 400),
			Row(0, 0, 10, 99),
			Row(1, 0, 1, 10),
			Row(1, 0, 0, 99),
			Row(1, 0, 75, 325),
			Row(16, static_cast<uint8>(EQ::skills::HIGHEST_SKILL), 10, 55),
			Row(1, 0, 2, 20),
		};

		auto *caps = SkillCaps::Instance();
		caps->ResetForEquivalenceTest();
		caps->LoadFromRecords(rows);
		const Snapshot from_rows = Capture();

		const auto image = SkillCaps::BuildImage(rows);
		caps->ResetForEquivalenceTest();
		TEST_ASSERT(caps->LoadFromBytes(image.data(), image.size()));
		const Snapshot from_file = Capture();

		TEST_ASSERT_EQUALS(from_file.cap_l1, from_rows.cap_l1);
		TEST_ASSERT_EQUALS(from_file.cap_l2, from_rows.cap_l2);
		TEST_ASSERT_EQUALS(from_file.cap_l75, from_rows.cap_l75);
		TEST_ASSERT_EQUALS(from_file.cap_l105, from_rows.cap_l105);
		TEST_ASSERT_EQUALS(from_file.cap_missing, from_rows.cap_missing);
		TEST_ASSERT_EQUALS(from_file.cap_edge, from_rows.cap_edge);
		TEST_ASSERT_EQUALS(from_file.train_hit, from_rows.train_hit);
		TEST_ASSERT_EQUALS(from_file.train_miss, from_rows.train_miss);
		TEST_ASSERT_EQUALS(from_file.max_level, from_rows.max_level);

		TEST_ASSERT_EQUALS(from_rows.cap_l1, 10u);
		TEST_ASSERT_EQUALS(from_rows.cap_l2, 20u);
		TEST_ASSERT_EQUALS(from_rows.cap_l75, 325u);
		TEST_ASSERT_EQUALS(from_rows.cap_missing, 0u);
		TEST_ASSERT_EQUALS(from_rows.cap_edge, 55u);
		TEST_ASSERT_EQUALS(from_rows.train_hit, static_cast<uint8>(1));
		TEST_ASSERT_EQUALS(from_rows.train_miss, static_cast<uint8>(0));
		TEST_ASSERT(from_rows.cap_l105 == 325u || from_rows.cap_l105 == 400u);

		caps->ResetForEquivalenceTest();
	}
};
