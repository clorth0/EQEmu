#pragma once

#include "combat.h"
#include "session.h"
#include "water_zone.h"
#include "zone_points.h"

#include <chrono>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

struct BotConfig {
	std::string host = "127.0.0.1";
	int login_port = 5998;
	int world_port = 9000;
	std::string account;
	std::string password;
	std::string character;
	std::string server_name;
	std::string zone; // expected zone short name; empty accepts whatever world sends
	std::vector<std::string> zones; // optional visit list; empty stays in the spawn zone
	int hops = 0; // used when zones is empty; 0 keeps the original single-zone stay
	int duration_sec = 30;
	float walk_delta = 20.0f;
	ZonePointDb db;
	std::string maps_dir;
	bool send_who = false;
	bool send_say = false;
	bool verbose = false;
	CombatConfig combat;
};

struct StepResult {
	bool ok = false;
	double ms = 0;
	std::string error;
};

struct HopResult {
	std::string from_zone;
	std::string to_zone;
	bool ok = false;
	std::string error;
};

struct BotResult {
	std::string account;
	std::string character;
	std::string zone;
	std::vector<std::string> visited_zones;
	std::vector<HopResult> hops;
	float spawn_x = 0;
	float spawn_y = 0;
	float spawn_z = 0;
	float final_x = 0;
	float final_y = 0;
	float final_z = 0;
	float walk_max_dist = 0;
	bool ok = false;
	std::string error;
	std::map<std::string, StepResult> steps;
	CombatStats combat;
	bool combat_enabled = false;
};

class HeadlessBot {
public:
	explicit HeadlessBot(BotConfig cfg);

	void Start();
	void Tick();
	bool Done() const { return m_done; }
	const BotResult &Result() const { return m_result; }

private:
	enum class Phase {
		Idle,
		LoginConnect,
		LoginHandshake,
		LoginAuth,
		ServerList,
		Play,
		WorldConnect,
		WorldLogin,
		CharSelect,
		NameApproval,
		CharCreate,
		EnterWorld,
		ZoneConnect,
		ZoneHandshake,
		InZone,
		WalkToZoneLine,
		ZoneChangeWait,
		WorldZoningConnect,
		WorldZoning,
		Disconnect,
		Done,
		Failed
	};

	void Fail(const std::string &step, const std::string &error);
	void BeginStep(const std::string &step);
	void FinishStep(const std::string &step);
	void Trace(const std::string &msg) const;
	double ElapsedMs() const;
	bool TimedOut(double limit_ms) const;

	void TickLogin();
	void TickWorld();
	void TickZone();
	void HandleLoginPacket(const AppPacket &app);
	void HandleWorldPacket(const AppPacket &app);
	void HandleZonePacket(const AppPacket &app);
	void SendLogin();
	void SendServerListRequest();
	void SendPlay(uint32_t server_id);
	void SendWorldLogin(bool zoning);
	void SendCrcAndEnter();
	void SendCharCreate();
	void SendZoneEntry();
	void SendPosition();
	void TickCombat();
	void StepToward(float dest_x, float dest_y, float dest_z);
	void HandleCombatPacket(const AppPacket &app);
	void ParseZoneSpawns(const AppPacket &app);
	void SendTarget(uint16_t spawn_id);
	void SendConsider(uint16_t spawn_id);
	void SendAutoAttack(bool on);
	void SendDeathAck();
	void ScanAntiCheatText(const AppPacket &app);
	void BeginDisconnect();
	void BeginZoneHop();
	void SendZoneChange(uint16_t zone_id);
	void SendPositionUpdate();
	void StepTowardZonePoint();
	bool PickZonePoint(std::string &error);
	float ZonePointDistance() const;
	float ZonePointArriveRadius() const;
	void ResetZoneHandshake();
	void RecordSpawnOrigin();
	void FinishStay();
	bool ResolveZonePath();
	bool HasNextHop() const;
	std::string NextHopZone() const;

	bool ParseServerList(const AppPacket &app);
	bool ParseLoginAccepted(const AppPacket &app);
	void ParseCharInfo(const AppPacket &app);
	void ParseOwnSpawn(const AppPacket &app);

	BotConfig m_cfg;
	BotResult m_result;
	Phase m_phase = Phase::Idle;
	bool m_done = false;
	std::string m_step;
	std::chrono::steady_clock::time_point m_step_start{};
	std::chrono::steady_clock::time_point m_phase_start{};
	std::chrono::steady_clock::time_point m_zone_start{};
	std::chrono::steady_clock::time_point m_last_move{};

	HeadlessSession m_login;
	HeadlessSession m_world;
	HeadlessSession m_zone;

	uint32_t m_account_id = 0;
	std::string m_session_key;
	std::string m_world_host;
	uint32_t m_server_id = 0;
	std::string m_zone_host;
	int m_zone_port = 0;
	bool m_have_character = false;
	bool m_sent_req_new_zone = false;
	bool m_sent_req_spawn = false;
	bool m_echoed_exp = false;
	bool m_sent_ready = false;
	bool m_seen_profile = false;
	bool m_zoning_enter_sent = false;
	uint16_t m_spawn_id = 0;
	uint16_t m_zone_id = 0;
	float m_x = 0;
	float m_y = 0;
	float m_z = 0;
	float m_heading = 0;
	uint8_t m_level = 1;
	float m_spawn_x = 0;
	float m_spawn_y = 0;
	float m_spawn_z = 0;
	bool m_have_spawn_origin = false;
	float m_walk_dir = 1;
	float m_walk_max_dist = 0;
	uint16_t m_move_seq = 0;
	bool m_logout_sent = false;
	bool m_logout_reply = false;
	std::chrono::steady_clock::time_point m_disconnect_start{};
	std::vector<std::string> m_path;
	size_t m_path_index = 0;
	std::string m_pending_zone;
	uint16_t m_pending_zone_id = 0;
	ZonePointTarget m_zone_point{};
	WaterZoneMap m_water;
	bool m_have_zone_point = false;
	bool m_zone_line_ready = false;
	int m_zone_boot_retries = 0;
	std::chrono::steady_clock::time_point m_zone_retry_at{};
	CombatController m_combat;
	bool m_combat_started = false;
	bool m_death_acked = false;
};
