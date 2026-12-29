#include "bot.h"

#include "crypt.h"
#include "common/eq_constants.h"
#include "common/eq_packet_structs.h"
#include "common/patches/titanium_structs.h"
#include "loginserver/login_types.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <unordered_map>

namespace {

// Titanium opcodes from utils/patches/patch_Titanium.conf and login_opcodes.conf.
constexpr uint16_t OP_SessionReady = 0x0001;
constexpr uint16_t OP_Login = 0x0002;
constexpr uint16_t OP_ServerListRequest = 0x0004;
constexpr uint16_t OP_PlayEverquestRequest = 0x000d;
constexpr uint16_t OP_ChatMessage = 0x0016;
constexpr uint16_t OP_LoginAccepted = 0x0017;
constexpr uint16_t OP_ServerListResponse = 0x0018;
constexpr uint16_t OP_PlayEverquestResponse = 0x0021;

constexpr uint16_t OP_SendLoginInfo = 0x4dd0;
constexpr uint16_t OP_SendCharInfo = 0x4513;
constexpr uint16_t OP_CharacterCreate = 0x10b2;
constexpr uint16_t OP_ApproveName = 0x3ea6;
constexpr uint16_t OP_EnterWorld = 0x7cba;
constexpr uint16_t OP_WorldClientReady = 0x5e99;
constexpr uint16_t OP_World_Client_CRC1 = 0x5072;
constexpr uint16_t OP_World_Client_CRC2 = 0x5b18;
constexpr uint16_t OP_ZoneServerInfo = 0x61b6;
constexpr uint16_t OP_WorldComplete = 0x509d;
constexpr uint16_t OP_ZoneUnavail = 0x407c;
constexpr uint16_t OP_ZoneEntry = 0x7213;
constexpr uint16_t OP_ZoneSpawns = 0x2e78;
constexpr uint16_t OP_NewZone = 0x0920;
constexpr uint16_t OP_ReqClientSpawn = 0x0322;
constexpr uint16_t OP_ReqNewZone = 0x7ac5;
constexpr uint16_t OP_PlayerProfile = 0x75df;
constexpr uint16_t OP_SendExpZonein = 0x0587;
constexpr uint16_t OP_ClientReady = 0x5e20;
constexpr uint16_t OP_ClientUpdate = 0x14cb;
constexpr uint16_t OP_ChannelMessage = 0x1004;
constexpr uint16_t OP_WhoAllRequest = 0x5cdd;
constexpr uint16_t OP_Logout = 0x61ff;
constexpr uint16_t OP_LogoutReply = 0x3cdc;
constexpr uint16_t OP_ZoneChange = 0x5dd8;
constexpr uint16_t OP_RequestClientZoneChange = 0x7834;
constexpr uint16_t OP_AutoAttack = 0x5e55;
constexpr uint16_t OP_TargetMouse = 0x6c47;
constexpr uint16_t OP_Consider = 0x65ca;
constexpr uint16_t OP_Death = 0x6160;
constexpr uint16_t OP_Damage = 0x5c78;
constexpr uint16_t OP_ExpUpdate = 0x5ecd;
constexpr uint16_t OP_NewSpawn = 0x1860;
constexpr uint16_t OP_DeleteSpawn = 0x55bc;
constexpr uint16_t OP_MobHealth = 0x0695;
constexpr uint16_t OP_HPUpdate = 0x3bcf;
constexpr uint16_t OP_BecomeCorpse = 0x4dbc;
constexpr uint16_t OP_SpecialMesg = 0x2372;
constexpr uint16_t OP_SimpleMessage = 0x673c;
constexpr uint16_t OP_FormattedMessage = 0x5a48;

// OP_WorldObjectsSent is 0x5f48 in patch_Titanium.conf. Keep the constant honest.
constexpr uint16_t OP_WorldObjectsSentTitanium = 0x5f48;

std::string ReadCString(const char *data, size_t len, size_t &off)
{
	std::string s;
	while (off < len && data[off] != 0) {
		s.push_back(data[off]);
		++off;
	}
	if (off < len) {
		++off;
	}
	return s;
}

uint32_t ReadU32(const char *data, size_t len, size_t &off)
{
	if (off + 4 > len) {
		off = len;
		return 0;
	}
	uint32_t v = 0;
	memcpy(&v, data + off, 4);
	off += 4;
	return v;
}

uint16_t ZoneIdFromShortName(const std::string &name)
{
	static const std::unordered_map<std::string, uint16_t> kIds = {
		{"qeynos", Zones::QEYNOS},
		{"qeynos2", Zones::QEYNOS2},
		{"qrg", Zones::QRG},
		{"qeytoqrg", Zones::QEYTOQRG},
		{"qcat", Zones::QCAT},
		{"blackburrow", Zones::BLACKBURROW},
		{"qey2hh1", Zones::QEY2HH1},
		{"highpass", Zones::HIGHPASS},
		{"highkeep", Zones::HIGHKEEP},
	};
	auto it = kIds.find(name);
	return it == kIds.end() ? 0 : it->second;
}

// Classic zone-line neighbours used when --hops is set without --zones.
// qeynos <-> qeynos2 <-> qeytoqrg is the South Qeynos city exit path.
const std::vector<std::string> &ClassicNeighbours(const std::string &zone)
{
	static const std::unordered_map<std::string, std::vector<std::string>> kAdj = {
		{"qeynos", {"qeynos2", "qcat"}},
		{"qeynos2", {"qeynos", "qeytoqrg", "qcat"}},
		{"qeytoqrg", {"qeynos2", "qrg", "blackburrow", "qey2hh1"}},
		{"qrg", {"qeytoqrg"}},
		{"qcat", {"qeynos", "qeynos2"}},
		{"blackburrow", {"qeytoqrg"}},
		{"qey2hh1", {"qeytoqrg"}},
	};
	static const std::vector<std::string> kEmpty;
	auto it = kAdj.find(zone);
	return it == kAdj.end() ? kEmpty : it->second;
}

std::vector<std::string> DefaultPathFrom(const std::string &start, int hops)
{
	std::vector<std::string> path;
	if (start.empty() || hops <= 0) {
		return path;
	}
	path.push_back(start);
	std::string current = start;
	std::string previous;
	for (int i = 0; i < hops; ++i) {
		const auto &nbrs = ClassicNeighbours(current);
		std::string next;
		// Prefer the documented outbound Qeynos path when it is available.
		if (current == "qeynos" && previous != "qeynos2") {
			next = "qeynos2";
		} else if (current == "qeynos2" && previous != "qeytoqrg") {
			next = "qeytoqrg";
		} else if (current == "qeytoqrg" && previous != "qey2hh1") {
			next = "qey2hh1";
		} else {
			for (const auto &n : nbrs) {
				if (n != previous) {
					next = n;
					break;
				}
			}
			if (next.empty() && !nbrs.empty()) {
				next = nbrs.front();
			}
		}
		if (next.empty()) {
			break;
		}
		previous = current;
		current = next;
		path.push_back(current);
	}
	return path;
}

} // namespace

HeadlessBot::HeadlessBot(BotConfig cfg)
	: m_cfg(std::move(cfg))
	, m_combat(m_cfg.combat)
{
	m_result.account = m_cfg.account;
	m_result.character = m_cfg.character;
	m_result.combat_enabled = m_cfg.combat.enabled;
}

void HeadlessBot::Trace(const std::string &msg) const
{
	if (m_cfg.verbose) {
		std::cerr << "[" << m_cfg.account << "] " << msg << "\n";
	}
}

double HeadlessBot::ElapsedMs() const
{
	return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - m_phase_start).count();
}

bool HeadlessBot::TimedOut(double limit_ms) const
{
	return ElapsedMs() > limit_ms;
}

void HeadlessBot::BeginStep(const std::string &step)
{
	m_step = step;
	m_step_start = std::chrono::steady_clock::now();
	m_phase_start = m_step_start;
}

void HeadlessBot::FinishStep(const std::string &step)
{
	StepResult r;
	r.ok = true;
	r.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - m_step_start).count();
	m_result.steps[step] = r;
}

void HeadlessBot::Fail(const std::string &step, const std::string &error)
{
	StepResult r;
	r.ok = false;
	r.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - m_step_start).count();
	r.error = error;
	m_result.steps[step] = r;
	if (m_cfg.combat.enabled) {
		m_result.combat = m_combat.Stats();
	}
	m_result.ok = false;
	m_result.error = step + ": " + error;
	m_phase = Phase::Failed;
	m_done = true;
	m_login.Close();
	m_world.Close();
	m_zone.Close();
	Trace("FAIL " + m_result.error);
}

void HeadlessBot::Start()
{
	BeginStep("login");
	m_phase = Phase::LoginConnect;
	if (!m_login.Connect(m_cfg.host, m_cfg.login_port)) {
		Fail("login", m_login.Error());
	}
}

void HeadlessBot::Tick()
{
	if (m_done) {
		return;
	}
	switch (m_phase) {
	case Phase::LoginConnect:
	case Phase::LoginHandshake:
	case Phase::LoginAuth:
	case Phase::ServerList:
	case Phase::Play:
		TickLogin();
		break;
	case Phase::WorldConnect:
	case Phase::WorldLogin:
	case Phase::CharSelect:
	case Phase::NameApproval:
	case Phase::CharCreate:
	case Phase::EnterWorld:
	case Phase::WorldZoningConnect:
	case Phase::WorldZoning:
		TickWorld();
		break;
	case Phase::ZoneConnect:
	case Phase::ZoneHandshake:
	case Phase::InZone:
	case Phase::WalkToZoneLine:
	case Phase::ZoneChangeWait:
	case Phase::Disconnect:
		TickZone();
		break;
	default:
		break;
	}
}

void HeadlessBot::TickLogin()
{
	if (m_phase == Phase::LoginConnect) {
		if (m_login.Connected()) {
			m_phase = Phase::LoginHandshake;
			m_phase_start = std::chrono::steady_clock::now();
			// SessionReady payload is a uint32 sequence.
			uint32_t seq = 2;
			m_login.Send(OP_SessionReady, &seq, sizeof(seq));
			Trace("sent session ready");
		} else if (m_login.Closed() || TimedOut(15000)) {
			Fail("login", m_login.Error().empty() ? "login session timed out" : m_login.Error());
		}
		return;
	}

	AppPacket app;
	while (m_login.Pop(app)) {
		HandleLoginPacket(app);
		if (m_done || m_phase == Phase::WorldConnect) {
			return;
		}
	}

	if (m_login.Closed() && m_phase != Phase::WorldConnect) {
		Fail(m_step, "login connection closed");
		return;
	}
	if (TimedOut(20000)) {
		Fail(m_step, "login step timed out");
	}
}

void HeadlessBot::HandleLoginPacket(const AppPacket &app)
{
	if (app.opcode == OP_ChatMessage && m_phase == Phase::LoginHandshake) {
		m_phase = Phase::LoginAuth;
		m_phase_start = std::chrono::steady_clock::now();
		SendLogin();
		return;
	}
	if (app.opcode == OP_LoginAccepted && m_phase == Phase::LoginAuth) {
		if (!ParseLoginAccepted(app)) {
			Fail("login", "login rejected");
			return;
		}
		FinishStep("login");
		BeginStep("server_select");
		m_phase = Phase::ServerList;
		SendServerListRequest();
		return;
	}
	if (app.opcode == OP_ServerListResponse && m_phase == Phase::ServerList) {
		if (!ParseServerList(app)) {
			Fail("server_select", "no matching world server");
			return;
		}
		m_phase = Phase::Play;
		m_phase_start = std::chrono::steady_clock::now();
		SendPlay(m_server_id);
		return;
	}
	if (app.opcode == OP_PlayEverquestResponse && m_phase == Phase::Play) {
		if (app.payload.size() < sizeof(LoginBaseMessage) + 1) {
			Fail("server_select", "short play response");
			return;
		}
		const auto *reply = reinterpret_cast<const LoginBaseReplyMessage *>(app.payload.data() + sizeof(LoginBaseMessage));
		if (!reply->success) {
			Fail("server_select", "play request rejected");
			return;
		}
		FinishStep("server_select");
		m_login.Close();
		BeginStep("world");
		m_phase = Phase::WorldConnect;
		if (!m_world.Connect(m_world_host.empty() ? m_cfg.host : m_world_host, m_cfg.world_port)) {
			Fail("world", m_world.Error());
		}
	}
}

void HeadlessBot::SendLogin()
{
	std::string plain = m_cfg.account;
	plain.push_back('\0');
	plain += m_cfg.password;
	plain.push_back('\0');

	const size_t enc_len = HeadlessCryptPaddedSize(plain.size());
	std::vector<char> packet(sizeof(LoginBaseMessage) + enc_len, 0);
	auto *hdr = reinterpret_cast<LoginBaseMessage *>(packet.data());
	hdr->sequence = 3;
	hdr->compressed = false;
	hdr->encrypt_type = 2;
	if (!HeadlessCryptBlock(plain.data(), plain.size(), packet.data() + sizeof(LoginBaseMessage), true)) {
		Fail("login", "credential encrypt failed");
		return;
	}
	m_login.Send(OP_Login, packet.data(), packet.size());
	Trace("sent login");
}

bool HeadlessBot::ParseLoginAccepted(const AppPacket &app)
{
	if (app.payload.size() < sizeof(LoginBaseMessage) + 8) {
		return false;
	}
	const size_t enc_len = app.payload.size() - sizeof(LoginBaseMessage);
	if (enc_len % 8 != 0) {
		return false;
	}
	std::vector<char> plain(enc_len, 0);
	if (!HeadlessCryptBlock(app.payload.data() + sizeof(LoginBaseMessage), enc_len, plain.data(), false)) {
		return false;
	}
	if (plain.size() < 10) {
		return false;
	}
	const bool success = plain[0] != 0;
	uint32_t lsid = 0;
	// Packed PlayerLoginReply: success, error, str[1], unk1, unk2, lsid, key[11]
	if (plain.size() < 23) {
		return false;
	}
	memcpy(&lsid, plain.data() + 8, 4);
	if (!success || lsid == 0) {
		return false;
	}
	m_account_id = lsid;
	m_session_key.assign(plain.data() + 12, strnlen(plain.data() + 12, 10));
	Trace("login accepted account " + std::to_string(m_account_id));
	return !m_session_key.empty();
}

void HeadlessBot::SendServerListRequest()
{
	LoginBaseMessage hdr{};
	hdr.sequence = 4;
	m_login.Send(OP_ServerListRequest, &hdr, sizeof(hdr));
}

bool HeadlessBot::ParseServerList(const AppPacket &app)
{
	const char *data = app.payload.data();
	size_t len = app.payload.size();
	size_t off = sizeof(LoginBaseMessage);
	if (len < off + 6) {
		return false;
	}
	off += 1; // success
	off += 4; // error id
	ReadCString(data, len, off); // reply string
	uint32_t count = ReadU32(data, len, off);
	struct Entry {
		std::string ip;
		uint32_t id = 0;
		std::string name;
	};
	std::vector<Entry> entries;
	for (uint32_t i = 0; i < count && off < len; ++i) {
		Entry e;
		e.ip = ReadCString(data, len, off);
		ReadU32(data, len, off); // type
		e.id = ReadU32(data, len, off);
		e.name = ReadCString(data, len, off);
		ReadCString(data, len, off); // country
		ReadCString(data, len, off); // language
		ReadU32(data, len, off); // status
		ReadU32(data, len, off); // players
		entries.push_back(std::move(e));
	}
	if (entries.empty()) {
		if (m_cfg.verbose) {
			std::cerr << "server list parse failed, payload " << len << " bytes, count field " << count << "\n";
			for (size_t i = 0; i < len && i < 128; ++i) {
				std::fprintf(stderr, "%02x%s", static_cast<unsigned char>(data[i]), (i + 1) % 16 == 0 ? "\n" : " ");
			}
			std::fprintf(stderr, "\n");
		}
		return false;
	}
	const Entry *pick = &entries.front();
	if (!m_cfg.server_name.empty()) {
		pick = nullptr;
		for (const auto &e : entries) {
			if (e.name == m_cfg.server_name) {
				pick = &e;
				break;
			}
		}
		if (!pick) {
			return false;
		}
	}
	m_server_id = pick->id;
	m_world_host = pick->ip.empty() ? m_cfg.host : pick->ip;
	Trace("selected world " + pick->name + " id " + std::to_string(m_server_id) + " at " + m_world_host);
	// Unregistered local worlds can list with server id 0. Play still uses that id.
	return !pick->name.empty() || !pick->ip.empty();
}

void HeadlessBot::SendPlay(uint32_t server_id)
{
	PlayEverquestRequest req{};
	req.base_header.sequence = 5;
	req.server_number = server_id;
	m_login.Send(OP_PlayEverquestRequest, &req, sizeof(req));
}

void HeadlessBot::TickWorld()
{
	if (m_phase == Phase::WorldConnect || m_phase == Phase::WorldZoningConnect) {
		if (m_world.Connected()) {
			if (m_phase == Phase::WorldZoningConnect) {
				SendWorldLogin(true);
				m_phase = Phase::WorldZoning;
				m_zoning_enter_sent = false;
			} else {
				BeginStep("world");
				SendWorldLogin(false);
				m_phase = Phase::WorldLogin;
			}
			m_phase_start = std::chrono::steady_clock::now();
		} else if (m_world.Closed() || TimedOut(15000)) {
			Fail(m_phase == Phase::WorldZoningConnect ? "zone_hop" : "world", "world session timed out");
		}
		return;
	}

	AppPacket app;
	while (m_world.Pop(app)) {
		HandleWorldPacket(app);
		if (m_done || m_phase == Phase::ZoneConnect) {
			return;
		}
	}

	if (m_phase == Phase::WorldZoning && !m_zoning_enter_sent && ElapsedMs() > 1000) {
		SendCrcAndEnter();
		m_zoning_enter_sent = true;
		Trace("sent zoning enter world after login");
	}
	if ((m_phase == Phase::EnterWorld || m_phase == Phase::WorldZoning) && m_world.Closed() && m_zone_port == 0) {
		Fail(m_phase == Phase::WorldZoning ? "zone_hop" : "enter_world", "world closed before zone info");
		return;
	}
	if (m_phase != Phase::ZoneConnect && TimedOut((m_phase == Phase::EnterWorld || m_phase == Phase::WorldZoning) ? 90000 : 30000)) {
		Fail(m_step, "world step timed out");
	}
}

void HeadlessBot::SendWorldLogin(bool zoning)
{
	LoginInfo info{};
	std::string id = std::to_string(m_account_id);
	memcpy(info.login_info, id.c_str(), std::min(id.size(), sizeof(info.login_info) - 1));
	size_t off = id.size() + 1;
	if (off + m_session_key.size() < sizeof(info.login_info)) {
		memcpy(info.login_info + off, m_session_key.c_str(), m_session_key.size());
	}
	info.zoning = zoning ? 1 : 0;
	m_world.Send(OP_SendLoginInfo, &info, sizeof(info));
	Trace(zoning ? "sent world zoning login info" : "sent world login info");
}

void HeadlessBot::HandleWorldPacket(const AppPacket &app)
{
	if (app.opcode == OP_SendCharInfo && (m_phase == Phase::WorldLogin || m_phase == Phase::CharCreate || m_phase == Phase::CharSelect)) {
		if (m_phase == Phase::WorldLogin) {
			FinishStep("world");
			BeginStep("character");
		}
		ParseCharInfo(app);
		m_phase = Phase::CharSelect;
		m_phase_start = std::chrono::steady_clock::now();
		if (m_have_character) {
			FinishStep("character");
			BeginStep("enter_world");
			SendCrcAndEnter();
			m_phase = Phase::EnterWorld;
			m_phase_start = std::chrono::steady_clock::now();
		} else if (m_phase == Phase::CharSelect) {
			NameApproval_Struct approval{};
			strncpy(approval.name, m_cfg.character.c_str(), sizeof(approval.name) - 1);
			approval.race_id = 1;  // Human
			approval.class_id = 1; // Warrior
			m_world.Send(OP_ApproveName, &approval, sizeof(approval));
			m_phase = Phase::NameApproval;
			m_phase_start = std::chrono::steady_clock::now();
			Trace("requested name approval");
		}
		return;
	}
	if (app.opcode == OP_ApproveName && (m_phase == Phase::NameApproval || m_phase == Phase::CharCreate)) {
		if (app.payload.empty() || app.payload[0] == 0) {
			Fail("character", "character name or creation rejected, reply bytes " + std::to_string(app.payload.size())
				+ (app.payload.empty() ? "" : " first " + std::to_string(static_cast<unsigned char>(app.payload[0]))));
			return;
		}
		if (m_phase == Phase::CharCreate) {
			return;
		}
		SendCharCreate();
		m_phase = Phase::CharCreate;
		m_phase_start = std::chrono::steady_clock::now();
		return;
	}
	if (app.opcode == OP_ZoneUnavail) {
		Fail(m_phase == Phase::WorldZoning ? "zone_hop" : "enter_world", "zone unavailable");
		return;
	}
	if (m_phase == Phase::WorldZoning && app.opcode == OP_EnterWorld && !m_zoning_enter_sent) {
		SendCrcAndEnter();
		m_zoning_enter_sent = true;
		Trace("sent zoning enter world");
		return;
	}
	if (app.opcode == OP_ZoneServerInfo && (m_phase == Phase::EnterWorld || m_phase == Phase::WorldZoning)) {
		if (app.payload.size() < sizeof(ZoneServerInfo_Struct)) {
			Fail(m_phase == Phase::WorldZoning ? "zone_hop" : "enter_world", "short zone server info");
			return;
		}
		const auto *zsi = reinterpret_cast<const ZoneServerInfo_Struct *>(app.payload.data());
		m_zone_host = zsi->ip;
		m_zone_port = zsi->port;
		if (m_zone_host.empty() || m_zone_host == "0.0.0.0") {
			m_zone_host = m_cfg.host;
		}
		m_world.Send(OP_WorldComplete, nullptr, 0);
		if (m_phase == Phase::EnterWorld) {
			FinishStep("enter_world");
		}
		BeginStep("zone_in");
		ResetZoneHandshake();
		m_phase = Phase::ZoneConnect;
		m_world.Close();
		if (!m_zone.Connect(m_zone_host, m_zone_port)) {
			Fail("zone_in", m_zone.Error());
		}
		Trace("connecting to zone " + m_zone_host + ":" + std::to_string(m_zone_port));
	}
}

void HeadlessBot::ParseCharInfo(const AppPacket &app)
{
	m_have_character = false;
	if (app.payload.size() < sizeof(Titanium::structs::CharacterSelect_Struct)) {
		return;
	}
	const auto *cs = reinterpret_cast<const Titanium::structs::CharacterSelect_Struct *>(app.payload.data());
	for (int i = 0; i < 10; ++i) {
		std::string name(cs->Name[i], strnlen(cs->Name[i], 64));
		if (name == m_cfg.character) {
			m_have_character = true;
			m_result.character = name;
			return;
		}
	}
}

void HeadlessBot::SendCharCreate()
{
	Titanium::structs::CharCreate_Struct cc{};
	cc.class_ = 1;
	cc.race = 1;
	cc.gender = 0;
	cc.start_zone = 1; // Qeynos
	cc.deity = 396;    // Agnostic
	// Human warrior base+class: STR 85 STA 85 AGI 80 DEX 75 WIS 75 INT 75 CHA 75, plus 25 points.
	cc.STR = 110;
	cc.STA = 85;
	cc.AGI = 80;
	cc.DEX = 75;
	cc.WIS = 75;
	cc.INT = 75;
	cc.CHA = 75;
	cc.tutorial = 0;
	m_world.Send(OP_CharacterCreate, &cc, sizeof(cc));
	Trace("sent character create");
}

void HeadlessBot::SendCrcAndEnter()
{
	// World clears the post-create tutorial flag when CRC1 arrives, and the
	// default rules leave checksum verification off, so the handler returns
	// before reading the body. A full Checksum_Struct is 2056 bytes, which
	// overflows the reliable-stream 512-byte send buffer if it is not fragmented.
	uint64_t crc = 0;
	m_world.Send(OP_World_Client_CRC1, &crc, sizeof(crc));
	m_world.Send(OP_World_Client_CRC2, &crc, sizeof(crc));
	m_world.Send(OP_WorldClientReady, nullptr, 0);
	EnterWorld_Struct ew{};
	strncpy(ew.name, m_cfg.character.c_str(), sizeof(ew.name) - 1);
	ew.tutorial = 0;
	ew.return_home = 0;
	m_world.Send(OP_EnterWorld, &ew, sizeof(ew));
	Trace("sent enter world");
}

void HeadlessBot::TickZone()
{
	if (m_phase == Phase::ZoneConnect) {
		if (m_zone.Connected()) {
			SendZoneEntry();
			m_phase = Phase::ZoneHandshake;
			m_phase_start = std::chrono::steady_clock::now();
		} else if (m_zone.Closed() || TimedOut(15000)) {
			Fail("zone_in", "zone session timed out");
		}
		return;
	}

	AppPacket app;
	while (m_zone.Pop(app)) {
		HandleZonePacket(app);
		if (m_done || m_phase == Phase::WorldZoningConnect) {
			return;
		}
	}

	if (m_phase == Phase::ZoneHandshake && TimedOut(30000)) {
		Fail("zone_in", "zone handshake timed out");
		return;
	}
	if (m_phase == Phase::WalkToZoneLine) {
		auto now = std::chrono::steady_clock::now();
		if (now - m_last_move > std::chrono::milliseconds(500)) {
			StepTowardZonePoint();
			m_last_move = now;
		}
		if (TimedOut(180000)) {
			Fail("zone_hop", "walk to zone line for " + m_pending_zone + " timed out");
		}
		return;
	}
	if (m_phase == Phase::ZoneChangeWait) {
		auto now = std::chrono::steady_clock::now();
		if (m_zone_retry_at.time_since_epoch().count() != 0 && now >= m_zone_retry_at) {
			m_zone_retry_at = {};
			SendZoneChange(m_pending_zone_id);
			Trace("retrying zone change to " + m_pending_zone);
		}
		if (now - m_last_move > std::chrono::milliseconds(500)) {
			SendPositionUpdate();
			m_last_move = now;
		}
		if (m_zone.Closed() || TimedOut(180000)) {
			Fail("zone_hop", "zone change to " + m_pending_zone + " timed out");
		}
		return;
	}
	if (m_phase == Phase::InZone) {
		auto now = std::chrono::steady_clock::now();
		if (m_cfg.combat.enabled) {
			if (m_zone.Closed()) {
				if (m_combat.Stats().died) {
					FinishStay();
				} else {
					Fail("combat", "zone connection closed during combat");
				}
				return;
			}
			if (now - m_last_move > std::chrono::milliseconds(500)) {
				TickCombat();
				m_last_move = now;
			}
			return;
		}
		if (now - m_last_move > std::chrono::milliseconds(500)) {
			SendPosition();
			m_last_move = now;
		}
		double stayed = std::chrono::duration<double>(now - m_zone_start).count();
		if (stayed >= m_cfg.duration_sec) {
			FinishStay();
		}
		return;
	}
	if (m_phase == Phase::Disconnect) {
		auto waited = std::chrono::steady_clock::now() - m_disconnect_start;
		if (m_logout_reply || m_zone.Closed() || waited > std::chrono::seconds(5)) {
			m_zone.Close();
			FinishStep("disconnect");
			m_result.ok = true;
			m_phase = Phase::Done;
			m_done = true;
		}
	}
}

void HeadlessBot::SendZoneEntry()
{
	ClientZoneEntry_Struct ze{};
	strncpy(ze.char_name, m_cfg.character.c_str(), sizeof(ze.char_name) - 1);
	m_zone.Send(OP_ZoneEntry, &ze, sizeof(ze));
	Trace("sent zone entry");
}

void HeadlessBot::HandleZonePacket(const AppPacket &app)
{
	if (app.opcode == OP_LogoutReply) {
		m_logout_reply = true;
	}
	if (m_cfg.combat.enabled) {
		HandleCombatPacket(app);
		ScanAntiCheatText(app);
	}
	if (m_phase == Phase::ZoneChangeWait && app.opcode == OP_ZoneChange) {
		if (app.payload.size() < sizeof(Titanium::structs::ZoneChange_Struct)) {
			Fail("zone_hop", "short zone change reply");
			return;
		}
		const auto *zc = reinterpret_cast<const Titanium::structs::ZoneChange_Struct *>(app.payload.data());
		if (zc->success != 1) {
			// ZoneNotReady (-1): world could not boot the target yet, often because
			// a prior dynamic zone is still inside its idle shutdown window.
			if (zc->success == -1 && m_zone_boot_retries < 20) {
				++m_zone_boot_retries;
				m_zone_retry_at = std::chrono::steady_clock::now() + std::chrono::seconds(6);
				Trace("zone " + m_pending_zone + " not ready, retry " + std::to_string(m_zone_boot_retries));
				return;
			}
			Fail("zone_hop", "zone change to " + m_pending_zone + " rejected, success " + std::to_string(zc->success));
			return;
		}
		if (zc->zoneID != m_pending_zone_id) {
			Fail("zone_hop", "zone change to " + m_pending_zone + " cancelled, server kept zone id " + std::to_string(zc->zoneID));
			return;
		}
		HopResult hop;
		hop.from_zone = m_result.zone;
		hop.to_zone = m_pending_zone;
		hop.ok = true;
		m_result.hops.push_back(hop);
		Trace("zone change accepted to " + m_pending_zone);
		FinishStep("zone_hop");
		m_zone.Close();
		m_zone_port = 0;
		m_phase = Phase::WorldZoningConnect;
		m_phase_start = std::chrono::steady_clock::now();
		if (!m_world.Connect(m_world_host.empty() ? m_cfg.host : m_world_host, m_cfg.world_port)) {
			Fail("zone_hop", m_world.Error());
		}
		return;
	}
	if (m_phase == Phase::ZoneHandshake || m_phase == Phase::InZone) {
		if (app.opcode == OP_PlayerProfile) {
			m_seen_profile = true;
			if (app.payload.size() >= sizeof(Titanium::structs::PlayerProfile_Struct)) {
				const auto *pp = reinterpret_cast<const Titanium::structs::PlayerProfile_Struct *>(app.payload.data());
				m_level = pp->level ? pp->level : 1;
				m_combat.NoteXp(pp->exp);
			}
		}
		if (app.opcode == OP_ZoneSpawns || app.opcode == OP_ZoneEntry || app.opcode == OP_NewSpawn) {
			ParseOwnSpawn(app);
			if (m_cfg.combat.enabled) {
				ParseZoneSpawns(app);
			}
		}
		if (app.opcode == OP_NewZone && app.payload.size() >= 96) {
			m_result.zone.assign(app.payload.data() + 64, strnlen(app.payload.data() + 64, 32));
			if (app.payload.size() >= sizeof(Titanium::structs::NewZone_Struct)) {
				const auto *nz = reinterpret_cast<const Titanium::structs::NewZone_Struct *>(app.payload.data());
				m_zone_id = nz->zone_id;
			} else {
				m_zone_id = ZoneIdFromShortName(m_result.zone);
			}
			if (!m_pending_zone.empty() && m_result.zone != m_pending_zone) {
				Fail("zone_in", "entered zone " + m_result.zone + " expected " + m_pending_zone);
				return;
			}
			if (m_pending_zone.empty() && !m_cfg.zone.empty() && m_result.zone != m_cfg.zone) {
				Fail("zone_in", "entered zone " + m_result.zone + " expected " + m_cfg.zone);
				return;
			}
			if (!m_sent_req_spawn) {
				m_zone.Send(OP_ReqClientSpawn, nullptr, 0);
				m_sent_req_spawn = true;
				Trace("requested client spawn");
			}
		}
		if ((app.opcode == OP_SendExpZonein || app.opcode == OP_WorldObjectsSentTitanium) && !m_echoed_exp) {
			m_zone.Send(OP_SendExpZonein, nullptr, 0);
			m_echoed_exp = true;
		}
		if (app.opcode == OP_WorldObjectsSentTitanium) {
			m_zone.Send(OP_WorldObjectsSentTitanium, nullptr, 0);
		}
	}

	if (m_phase == Phase::ZoneHandshake) {
		if (m_seen_profile && !m_sent_req_new_zone) {
			m_zone.Send(OP_ReqNewZone, nullptr, 0);
			m_sent_req_new_zone = true;
			Trace("requested new zone");
		}
		if (m_echoed_exp && !m_sent_ready) {
			m_zone.Send(OP_ClientReady, nullptr, 0);
			m_sent_ready = true;
			FinishStep("zone_in");
			BeginStep(m_cfg.combat.enabled ? "combat" : "stay");
			m_phase = Phase::InZone;
			m_zone_start = std::chrono::steady_clock::now();
			m_last_move = m_zone_start;
			if (m_cfg.send_who) {
				Titanium::structs::Who_All_Struct who{};
				who.wrace = 0xffffffff;
				who.wclass = 0xffffffff;
				who.lvllow = 0xffffffff;
				who.lvlhigh = 0xffffffff;
				who.gmlookup = 0xffffffff;
				m_zone.Send(OP_WhoAllRequest, &who, sizeof(who));
			}
			if (m_cfg.send_say) {
				const char *msg = "headless client online";
				std::vector<char> buf(sizeof(ChannelMessage_Struct) + strlen(msg) + 1, 0);
				auto *cm = reinterpret_cast<ChannelMessage_Struct *>(buf.data());
				strncpy(cm->sender, m_cfg.character.c_str(), sizeof(cm->sender) - 1);
				cm->language = 0;
				cm->chan_num = 8; // say
				memcpy(buf.data() + sizeof(ChannelMessage_Struct), msg, strlen(msg) + 1);
				m_zone.Send(OP_ChannelMessage, buf.data(), buf.size());
			}
			RecordSpawnOrigin();
			if (m_cfg.combat.enabled && !m_combat_started) {
				m_combat.SetSelf(m_spawn_id, m_level, m_x, m_y, m_z);
				m_combat.Start();
				m_combat_started = true;
				Trace("combat mode started");
			}
			if (m_result.visited_zones.empty() || m_result.visited_zones.back() != m_result.zone) {
				m_result.visited_zones.push_back(m_result.zone);
			}
			if (!ResolveZonePath()) {
				return;
			}
			Trace("zone ready in " + m_result.zone);
		}
	}
}

void HeadlessBot::ParseOwnSpawn(const AppPacket &app)
{
	const size_t stride = sizeof(Titanium::structs::Spawn_Struct);
	if (stride == 0 || app.payload.size() < stride) {
		return;
	}
	const size_t count = app.payload.size() / stride;
	for (size_t i = 0; i < count; ++i) {
		const auto *sp = reinterpret_cast<const Titanium::structs::Spawn_Struct *>(app.payload.data() + i * stride);
		std::string name(sp->name, strnlen(sp->name, 64));
		if (name == m_cfg.character) {
			m_spawn_id = static_cast<uint16_t>(sp->spawnId);
			m_x = static_cast<float>(sp->x) / 8.0f;
			m_y = static_cast<float>(sp->y) / 8.0f;
			m_z = static_cast<float>(sp->z) / 8.0f;
			m_level = sp->level ? sp->level : m_level;
			if (m_move_seq == 0) {
				RecordSpawnOrigin();
			}
			m_combat.SetSelf(m_spawn_id, m_level, m_x, m_y, m_z);
			Trace("own spawn id " + std::to_string(m_spawn_id) + " at " + std::to_string(m_x) + "," + std::to_string(m_y));
			return;
		}
	}
}

void HeadlessBot::RecordSpawnOrigin()
{
	m_spawn_x = m_x;
	m_spawn_y = m_y;
	m_spawn_z = m_z;
	m_have_spawn_origin = true;
	m_walk_dir = 1.0f;
	m_walk_max_dist = 0;
	m_result.spawn_x = m_x;
	m_result.spawn_y = m_y;
	m_result.spawn_z = m_z;
}

void HeadlessBot::SendPositionUpdate()
{
	m_result.final_x = m_x;
	m_result.final_y = m_y;
	m_result.final_z = m_z;
	Titanium::structs::PlayerPositionUpdateClient_Struct upd{};
	upd.spawn_id = m_spawn_id;
	upd.sequence = ++m_move_seq;
	upd.x_pos = m_x;
	upd.y_pos = m_y;
	upd.z_pos = m_z;
	upd.heading = static_cast<uint16_t>(static_cast<int>(m_heading * 4.0f) & 0x0fff);
	m_zone.Send(OP_ClientUpdate, &upd, sizeof(upd));
}

void HeadlessBot::SendPosition()
{
	if (!m_have_spawn_origin) {
		RecordSpawnOrigin();
	}
	m_x += m_walk_dir * 1.0f;
	const float delta = m_cfg.walk_delta > 0 ? m_cfg.walk_delta : 20.0f;
	if (m_x > m_spawn_x + delta || m_x < m_spawn_x - delta) {
		m_walk_dir = -m_walk_dir;
	}
	const float dx = m_x - m_spawn_x;
	const float dy = m_y - m_spawn_y;
	const float dist = std::sqrt(dx * dx + dy * dy);
	if (dist > m_walk_max_dist) {
		m_walk_max_dist = dist;
	}
	m_result.walk_max_dist = m_walk_max_dist;
	SendPositionUpdate();
}

float HeadlessBot::ZonePointDistance() const
{
	if (!m_have_zone_point || m_zone_point.wildcard) {
		return 0;
	}
	const float dx = m_zone_point.x - m_x;
	const float dy = m_zone_point.y - m_y;
	return std::sqrt(dx * dx + dy * dy);
}

float HeadlessBot::ZonePointArriveRadius() const
{
	// ZONEPOINT_ZONE_RANGE is 40000 (200^2), but a loaded water map also
	// requires the client to stand inside the zone-line region. Walk onto
	// the zone_points coordinate rather than stopping at the 200 unit edge.
	float radius = 2.0f;
	if (m_zone_point.buffer > 0 && m_zone_point.buffer < radius) {
		radius = m_zone_point.buffer;
	}
	return radius;
}

bool HeadlessBot::PickZonePoint(std::string &error)
{
	std::vector<ZonePointTarget> points;
	if (!LoadZonePoints(m_cfg.db, m_result.zone, m_pending_zone_id, points, error)) {
		return false;
	}
	const ZonePointTarget *best = nullptr;
	float best_dist = 0;
	for (const auto &zp : points) {
		if (zp.wildcard) {
			m_zone_point = zp;
			m_have_zone_point = true;
			return true;
		}
		const float dx = zp.x - m_x;
		const float dy = zp.y - m_y;
		const float dist = std::sqrt(dx * dx + dy * dy);
		if (!best || dist < best_dist) {
			best = &zp;
			best_dist = dist;
		}
	}
	if (!best) {
		error = "no usable zone point from " + m_result.zone + " to " + m_pending_zone;
		return false;
	}
	m_zone_point = *best;
	m_have_zone_point = true;
	m_water.Load(m_cfg.maps_dir, m_result.zone);
	if (m_water.Loaded()) {
		float zx = m_zone_point.x;
		float zy = m_zone_point.y;
		float zz = m_zone_point.z;
		if (!m_water.FindZoneLineNear(m_zone_point.x, m_zone_point.y, m_zone_point.z, 200.0f, zx, zy, zz)) {
			error = "no water-map zone line within 200 units of zone point for " + m_pending_zone;
			return false;
		}
		m_zone_point.x = zx;
		m_zone_point.y = zy;
		m_zone_point.z = zz;
		Trace("water-map zone line at " + std::to_string(zx) + "," + std::to_string(zy) + "," + std::to_string(zz));
	}
	return true;
}

void HeadlessBot::StepTowardZonePoint()
{
	if (!m_have_zone_point) {
		Fail("zone_hop", "missing zone point for " + m_pending_zone);
		return;
	}
	if (m_zone_point.wildcard || ZonePointDistance() <= ZonePointArriveRadius() || m_zone_line_ready) {
		if (!m_zone_point.wildcard) {
			m_x = m_zone_point.x;
			m_y = m_zone_point.y;
			m_z = m_zone_point.z;
		}
		SendPositionUpdate();
		if (!m_zone_line_ready) {
			// Let the zone apply this position before OP_ZoneChange.
			m_zone_line_ready = true;
			Trace("at zone line for " + m_pending_zone + " dist " + std::to_string(ZonePointDistance()));
			return;
		}
		m_phase = Phase::ZoneChangeWait;
		m_phase_start = std::chrono::steady_clock::now();
		m_zone_boot_retries = 0;
		m_zone_retry_at = {};
		SendZoneChange(m_pending_zone_id);
		return;
	}
	const float dx = m_zone_point.x - m_x;
	const float dy = m_zone_point.y - m_y;
	const float dz = m_zone_point.z - m_z;
	const float dist = std::sqrt(dx * dx + dy * dy);
	const float step = 15.0f; // 30 units/sec at the 500 ms tick
	if (dist <= step) {
		m_x = m_zone_point.x;
		m_y = m_zone_point.y;
		m_z = m_zone_point.z;
	} else {
		m_x += dx / dist * step;
		m_y += dy / dist * step;
		m_z += dz / dist * step;
	}
	SendPositionUpdate();
}

void HeadlessBot::ResetZoneHandshake()
{
	m_sent_req_new_zone = false;
	m_sent_req_spawn = false;
	m_echoed_exp = false;
	m_sent_ready = false;
	m_seen_profile = false;
	m_spawn_id = 0;
	m_have_spawn_origin = false;
	m_move_seq = 0;
	m_logout_sent = false;
	m_logout_reply = false;
	m_zoning_enter_sent = false;
	m_have_zone_point = false;
	m_zone_line_ready = false;
	m_zone_boot_retries = 0;
	m_zone_retry_at = {};
	m_combat_started = false;
	m_death_acked = false;
	m_heading = 0;
}

bool HeadlessBot::ResolveZonePath()
{
	if (!m_path.empty()) {
		if (m_path_index < m_path.size() && m_path[m_path_index] != m_result.zone) {
			Fail("zone_in", "entered zone " + m_result.zone + " expected " + m_path[m_path_index]);
			return false;
		}
		return true;
	}
	if (!m_cfg.zones.empty()) {
		m_path = m_cfg.zones;
		if (m_path.front() != m_result.zone) {
			m_path.insert(m_path.begin(), m_result.zone);
		}
		m_path_index = 0;
		return true;
	}
	if (m_cfg.hops > 0) {
		m_path = DefaultPathFrom(m_result.zone, m_cfg.hops);
		if (static_cast<int>(m_path.size()) < m_cfg.hops + 1) {
			Fail("zone_in", "no default Classic path of " + std::to_string(m_cfg.hops) + " hops from " + m_result.zone);
			return false;
		}
		m_path_index = 0;
		Trace("default zone path hops " + std::to_string(m_cfg.hops));
		return true;
	}
	m_path = {m_result.zone};
	m_path_index = 0;
	return true;
}

bool HeadlessBot::HasNextHop() const
{
	return m_path_index + 1 < m_path.size();
}

std::string HeadlessBot::NextHopZone() const
{
	if (!HasNextHop()) {
		return {};
	}
	return m_path[m_path_index + 1];
}

void HeadlessBot::FinishStay()
{
	if (m_cfg.combat.enabled) {
		m_result.combat = m_combat.Stats();
		FinishStep("combat");
	} else {
		FinishStep("stay");
	}
	m_result.final_x = m_x;
	m_result.final_y = m_y;
	m_result.final_z = m_z;
	m_result.walk_max_dist = m_walk_max_dist;
	if (m_cfg.combat.enabled && m_result.combat.died) {
		BeginDisconnect();
		return;
	}
	if (HasNextHop()) {
		BeginZoneHop();
		return;
	}
	BeginDisconnect();
}

void HeadlessBot::BeginZoneHop()
{
	m_pending_zone = NextHopZone();
	m_pending_zone_id = ZoneIdFromShortName(m_pending_zone);
	if (m_pending_zone.empty() || m_pending_zone_id == 0) {
		Fail("zone_hop", "unknown next zone " + m_pending_zone);
		return;
	}
	++m_path_index;
	BeginStep("zone_hop");
	std::string error;
	if (!PickZonePoint(error)) {
		Fail("zone_hop", error);
		return;
	}
	m_have_zone_point = true;
	m_phase = Phase::WalkToZoneLine;
	m_phase_start = std::chrono::steady_clock::now();
	m_last_move = m_phase_start;
	m_zone_line_ready = false;
	Trace("walking to zone line for " + m_pending_zone + " at "
		+ std::to_string(m_zone_point.x) + "," + std::to_string(m_zone_point.y)
		+ " dist " + std::to_string(ZonePointDistance()));
	StepTowardZonePoint();
}

void HeadlessBot::SendZoneChange(uint16_t zone_id)
{
	Titanium::structs::ZoneChange_Struct zc{};
	strncpy(zc.char_name, m_cfg.character.c_str(), sizeof(zc.char_name) - 1);
	zc.zoneID = zone_id;
	zc.instanceID = 0;
	zc.y = m_y;
	zc.x = m_x;
	zc.z = m_z;
	zc.zone_reason = 0;
	zc.success = 0;
	m_zone.Send(OP_ZoneChange, &zc, sizeof(zc));
	Trace("requested zone change to " + m_pending_zone + " id " + std::to_string(zone_id)
		+ " at " + std::to_string(m_x) + "," + std::to_string(m_y));
}

void HeadlessBot::BeginDisconnect()
{
	BeginStep("disconnect");
	m_phase = Phase::Disconnect;
	m_disconnect_start = std::chrono::steady_clock::now();
	if (!m_logout_sent) {
		m_zone.Send(OP_Logout, nullptr, 0);
		m_logout_sent = true;
	}
}

void HeadlessBot::ParseZoneSpawns(const AppPacket &app)
{
	const size_t stride = sizeof(Titanium::structs::Spawn_Struct);
	if (stride == 0 || app.payload.size() < stride) {
		return;
	}
	const size_t count = app.payload.size() / stride;
	for (size_t i = 0; i < count; ++i) {
		const auto *sp = reinterpret_cast<const Titanium::structs::Spawn_Struct *>(app.payload.data() + i * stride);
		CombatSpawn cs;
		cs.id = static_cast<uint16_t>(sp->spawnId);
		cs.name.assign(sp->name, strnlen(sp->name, 64));
		cs.npc = sp->NPC;
		cs.class_id = sp->class_;
		cs.bodytype = sp->bodytype;
		cs.level = sp->level;
		cs.hp_pct = sp->curHp;
		cs.invis = sp->invis;
		cs.pet_owner = sp->petOwnerId;
		cs.is_pet = sp->is_pet;
		cs.x = static_cast<float>(sp->x) / 8.0f;
		cs.y = static_cast<float>(sp->y) / 8.0f;
		cs.z = static_cast<float>(sp->z) / 8.0f;
		cs.dead = (sp->NPC == 2 || sp->NPC == 3 || sp->curHp == 0);
		m_combat.UpsertSpawn(cs);
	}
}

void HeadlessBot::SendTarget(uint16_t spawn_id)
{
	ClientTarget_Struct t{};
	t.new_target = spawn_id;
	m_zone.Send(OP_TargetMouse, &t, sizeof(t));
	Trace("target spawn " + std::to_string(spawn_id));
}

void HeadlessBot::SendConsider(uint16_t spawn_id)
{
	Consider_Struct con{};
	con.playerid = m_spawn_id;
	con.targetid = spawn_id;
	m_zone.Send(OP_Consider, &con, sizeof(con));
	Trace("consider spawn " + std::to_string(spawn_id));
}

void HeadlessBot::SendAutoAttack(bool on)
{
	uint32_t flag = on ? 1 : 0;
	m_zone.Send(OP_AutoAttack, &flag, sizeof(flag));
	Trace(on ? "auto attack on" : "auto attack off");
}

void HeadlessBot::SendDeathAck()
{
	if (m_death_acked) {
		return;
	}
	Death_Struct ds{};
	ds.spawn_id = m_spawn_id;
	ds.killer_id = 0;
	ds.corpseid = m_spawn_id;
	ds.attack_skill = 28; // hand to hand; Handle_OP_Death rejects skill ids above HIGHEST_SKILL
	m_zone.Send(OP_Death, &ds, sizeof(ds));
	m_death_acked = true;
	Trace("acked own death");
}

void HeadlessBot::ScanAntiCheatText(const AppPacket &app)
{
	if (app.payload.empty()) {
		return;
	}
	if (app.opcode != OP_ChannelMessage && app.opcode != OP_SpecialMesg
		&& app.opcode != OP_SimpleMessage && app.opcode != OP_FormattedMessage) {
		return;
	}
	std::string text(app.payload.data(), app.payload.size());
	for (char &c : text) {
		if (static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) > 126) {
			c = ' ';
		}
	}
	m_combat.NoteText(text);
}

void HeadlessBot::HandleCombatPacket(const AppPacket &app)
{
	if (app.opcode == OP_ClientUpdate && app.payload.size() >= sizeof(Titanium::structs::PlayerPositionUpdateServer_Struct)) {
		const auto *upd = reinterpret_cast<const Titanium::structs::PlayerPositionUpdateServer_Struct *>(app.payload.data());
		if (upd->spawn_id != m_spawn_id) {
			m_combat.UpdateSpawnPosition(
				upd->spawn_id,
				static_cast<float>(upd->x_pos) / 8.0f,
				static_cast<float>(upd->y_pos) / 8.0f,
				static_cast<float>(upd->z_pos) / 8.0f
			);
		}
		return;
	}
	if (app.opcode == OP_DeleteSpawn && app.payload.size() >= sizeof(Titanium::structs::DeleteSpawn_Struct)) {
		const auto *ds = reinterpret_cast<const Titanium::structs::DeleteSpawn_Struct *>(app.payload.data());
		m_combat.RemoveSpawn(static_cast<uint16_t>(ds->spawn_id));
		return;
	}
	if (app.opcode == OP_Damage && app.payload.size() >= sizeof(CombatDamage_Struct)) {
		const auto *dmg = reinterpret_cast<const CombatDamage_Struct *>(app.payload.data());
		m_combat.NoteDamage(dmg->source, dmg->target, dmg->damage);
		return;
	}
	if (app.opcode == OP_Death && app.payload.size() >= sizeof(Death_Struct)) {
		const auto *ds = reinterpret_cast<const Death_Struct *>(app.payload.data());
		m_combat.NoteDeath(ds->spawn_id, ds->killer_id);
		if (ds->spawn_id == m_spawn_id) {
			SendDeathAck();
		}
		return;
	}
	if (app.opcode == OP_BecomeCorpse && app.payload.size() >= sizeof(BecomeCorpse_Struct)) {
		const auto *bc = reinterpret_cast<const BecomeCorpse_Struct *>(app.payload.data());
		if (bc->spawn_id == m_spawn_id) {
			m_combat.NoteOwnDeath();
			SendDeathAck();
		} else {
			m_combat.MarkDead(static_cast<uint16_t>(bc->spawn_id));
		}
		return;
	}
	if (app.opcode == OP_ExpUpdate && app.payload.size() >= sizeof(ExpUpdate_Struct)) {
		const auto *eu = reinterpret_cast<const ExpUpdate_Struct *>(app.payload.data());
		m_combat.NoteXpBar(eu->exp);
		return;
	}
	if (app.opcode == OP_MobHealth && app.payload.size() >= sizeof(MobHealth_Struct)) {
		const auto *hp = reinterpret_cast<const MobHealth_Struct *>(app.payload.data());
		if (hp->hp == 0) {
			m_combat.MarkDead(hp->entity_id);
		}
		return;
	}
}

void HeadlessBot::StepToward(float dest_x, float dest_y, float dest_z)
{
	m_heading = CombatController::HeadingTo(m_x, m_y, dest_x, dest_y);
	const float dx = dest_x - m_x;
	const float dy = dest_y - m_y;
	const float dz = dest_z - m_z;
	const float dist = std::sqrt(dx * dx + dy * dy);
	const float step = m_cfg.combat.walk_step > 0 ? m_cfg.combat.walk_step : 15.0f;
	if (dist <= step) {
		m_x = dest_x;
		m_y = dest_y;
		m_z = dest_z;
	} else if (dist > 0) {
		m_x += dx / dist * step;
		m_y += dy / dist * step;
		m_z += dz / dist * step;
	}
	const float from_spawn_x = m_x - m_spawn_x;
	const float from_spawn_y = m_y - m_spawn_y;
	const float walked = std::sqrt(from_spawn_x * from_spawn_x + from_spawn_y * from_spawn_y);
	if (walked > m_walk_max_dist) {
		m_walk_max_dist = walked;
	}
	m_result.walk_max_dist = m_walk_max_dist;
	m_combat.SetSelfPosition(m_x, m_y, m_z);
	SendPositionUpdate();
}

void HeadlessBot::TickCombat()
{
	if (!m_combat_started) {
		m_combat.SetSelf(m_spawn_id, m_level, m_x, m_y, m_z);
		m_combat.Start();
		m_combat_started = true;
	}
	m_combat.SetSelfPosition(m_x, m_y, m_z);
	const double stayed = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_zone_start).count();
	CombatIntent intent = m_combat.Tick(stayed);
	if (intent.send_death_ack) {
		SendDeathAck();
	}
	if (intent.send_auto_attack_off) {
		SendAutoAttack(false);
	}
	if (intent.send_target) {
		SendTarget(intent.target_id);
	}
	if (intent.send_consider) {
		SendConsider(intent.target_id);
	}
	if (intent.send_auto_attack_on) {
		SendAutoAttack(true);
	}
	if (intent.finished) {
		m_result.combat = m_combat.Stats();
		Trace(std::string("combat finished phase ") + CombatController::PhaseName(intent.phase)
			+ " kills " + std::to_string(m_result.combat.kills)
			+ (m_result.combat.died ? " died" : ""));
		FinishStay();
		return;
	}
	if (intent.moving) {
		StepToward(intent.dest_x, intent.dest_y, intent.dest_z);
		return;
	}
	if (intent.target_id != 0) {
		m_heading = intent.heading;
	}
	SendPositionUpdate();
}
