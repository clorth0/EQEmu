#include "combat.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

int g_fails = 0;

void Expect(bool cond, const char *msg)
{
	if (!cond) {
		std::fprintf(stderr, "FAIL: %s\n", msg);
		++g_fails;
	}
}

CombatSpawn Npc(uint16_t id, const char *name, float x, float y, uint8_t level = 1, uint8_t class_id = 1)
{
	CombatSpawn sp;
	sp.id = id;
	sp.name = name;
	sp.npc = 1;
	sp.class_id = class_id;
	sp.bodytype = 1;
	sp.level = level;
	sp.hp_pct = 100;
	sp.x = x;
	sp.y = y;
	sp.z = 0;
	return sp;
}

} // namespace

int main()
{
	Expect(CombatController::IsAttackable(Npc(10, "a_snake", 5, 0), 1, 1, 8), "snake is attackable");
	Expect(!CombatController::IsAttackable(Npc(11, "Guard_Smith", 5, 0), 1, 1, 8), "guard skipped");
	Expect(!CombatController::IsAttackable(Npc(12, "a_merchant", 5, 0, 30, 41), 1, 1, 8), "merchant skipped");
	CombatSpawn corpse = Npc(13, "a_snake", 5, 0);
	corpse.npc = 3;
	Expect(!CombatController::IsAttackable(corpse, 1, 1, 8), "corpse skipped");
	CombatSpawn pet = Npc(14, "a_pet", 5, 0);
	pet.is_pet = 1;
	pet.pet_owner = 99;
	Expect(!CombatController::IsAttackable(pet, 1, 1, 8), "pet skipped");
	CombatSpawn player = Npc(15, "Bob", 5, 0);
	player.npc = 0;
	Expect(!CombatController::IsAttackable(player, 1, 1, 8), "player skipped");
	Expect(!CombatController::IsAttackable(Npc(16, "a_giant", 5, 0, 20), 1, 1, 8), "high level skipped");

	CombatConfig cfg;
	cfg.enabled = true;
	cfg.radius = 50;
	cfg.max_kills = 2;
	cfg.duration_sec = 30;
	cfg.melee_range = 14;
	CombatController combat(cfg);
	combat.SetSelf(1, 1, 0, 0, 0);
	combat.UpsertSpawn(Npc(20, "far_rat", 40, 0));
	combat.UpsertSpawn(Npc(21, "near_rat", 8, 0));
	combat.UpsertSpawn(Npc(22, "Guard_Smith", 3, 0));
	combat.Start();

	CombatIntent intent = combat.Tick(0);
	Expect(combat.TargetId() == 21, "picks nearest attackable npc");
	Expect(intent.phase == CombatPhase::Engaging, "near target starts engaging");
	Expect(intent.send_target && intent.send_consider && intent.send_auto_attack_on, "engage sends target consider attack");
	Expect(combat.Stats().npcs_engaged == 1, "engaged count");

	intent = combat.Tick(1);
	Expect(intent.phase == CombatPhase::Fighting, "stays fighting in melee");
	Expect(!intent.send_auto_attack_on, "does not re-send auto attack every tick");

	combat.NoteDamage(1, 21, 12);
	combat.NoteDeath(21, 1);
	combat.NoteDeath(21, 1);
	Expect(combat.Stats().kills == 1, "kill counted once");
	Expect(combat.Stats().damage_dealt == 12, "damage counted");

	intent = combat.Tick(2);
	Expect(combat.TargetId() == 20, "picks next nearest after kill");
	Expect(intent.phase == CombatPhase::Walking, "walks to next target");
	Expect(intent.moving, "issues movement toward next target");

	combat.SetSelfPosition(30, 0, 0);
	intent = combat.Tick(3);
	Expect(intent.phase == CombatPhase::Engaging, "engages after closing range");

	combat.NoteDeath(20, 1);
	Expect(combat.Stats().kills == 2, "second kill");
	intent = combat.Tick(4);
	Expect(intent.finished, "stops at max kills");
	Expect(intent.send_auto_attack_off, "turns auto attack off when done");

	CombatController timed(cfg);
	timed.SetSelf(1, 1, 0, 0, 0);
	timed.Start();
	intent = timed.Tick(0);
	Expect(intent.phase == CombatPhase::Seeking, "seeks when no npc in radius");
	intent = timed.Tick(30);
	Expect(intent.finished, "stops at duration");

	CombatController death(cfg);
	death.SetSelf(1, 1, 0, 0, 0);
	death.UpsertSpawn(Npc(30, "a_wolf", 5, 0, 5));
	death.Start();
	death.Tick(0);
	death.NoteOwnDeath();
	intent = death.Tick(1);
	Expect(death.Stats().died, "records own death");
	Expect(intent.send_death_ack, "acks death");
	Expect(intent.finished, "death ends the combat loop");

	CombatController watch(cfg);
	watch.NoteText("You have entered qeynos");
	Expect(!watch.Stats().anticheat_triggered, "normal text is not anti-cheat");
	watch.NoteText("[MQGhost] account was caught not sending the proper packets");
	Expect(watch.Stats().anticheat_triggered, "sees MQGhost text");
	watch.NoteXp(100);
	watch.NoteXp(140);
	Expect(watch.Stats().xp_start == 100 && watch.Stats().xp_end == 140, "xp start and end");

	Expect(CombatController::Distance(0, 0, 3, 4) == 5.0f, "distance");
	const float heading = CombatController::HeadingTo(0, 0, 0, 10);
	Expect(heading >= 0.0f && heading <= 512.0f, "heading in EQ range");

	if (g_fails) {
		std::fprintf(stderr, "%d combat tests failed\n", g_fails);
		return 1;
	}
	std::printf("combat tests passed\n");
	return 0;
}
