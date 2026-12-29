#include "bot.h"
#include "crypt.h"
#include "common/event/event_loop.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace {

void Usage()
{
	std::cerr
		<< "headless_client --host HOST --password PASS [options]\n"
		<< "  --login-port N       Titanium login UDP port (default 5998)\n"
		<< "  --world-port N       world UDP port (default 9000)\n"
		<< "  --account-prefix S   account name prefix (default headless)\n"
		<< "  --account S          single account name (overrides prefix+index)\n"
		<< "  --count N            concurrent bots (default 1)\n"
		<< "  --ramp N             bots started per second (default 5)\n"
		<< "  --duration SEC       seconds to stay in each zone (default 30)\n"
		<< "  --zone NAME          require this zone short name\n"
		<< "  --zones LIST         comma-separated zones to visit, e.g. qeynos,qeynos2,qeytoqrg\n"
		<< "  --hops N             zone hops along the default Classic path (default 0)\n"
		<< "  --walk-delta N       walk bound around spawn, in units (default 20)\n"
		<< "  --db-host HOST       zone_points database host (default 127.0.0.1)\n"
		<< "  --db-port N          zone_points database port (default 3306)\n"
		<< "  --db-user USER       zone_points database user\n"
		<< "  --db-password PASS   zone_points database password\n"
		<< "  --db-name NAME       zone_points database name\n"
		<< "  --maps-dir PATH      maps directory with water/*.wtr for zone-line arrival\n"
		<< "  --server NAME        world long name; default is the first listed\n"
		<< "  --json PATH          write summary JSON\n"
		<< "  --who                send /who after zone-in\n"
		<< "  --say                send a say message after zone-in\n"
		<< "  --combat             melee nearest attackable NPCs after zone-in (off by default)\n"
		<< "  --combat-radius N    search radius in units (default 400)\n"
		<< "  --max-kills N        stop combat after this many kills (default 3)\n"
		<< "  --combat-duration SEC  stop combat after this many seconds (default 20)\n"
		<< "  --verbose            log each bot step\n";
}

std::string CharName(int index)
{
	// Letters only, first upper, rest lower, no triple repeats, unique per index.
	std::string name = "Hcxq";
	name.push_back(static_cast<char>('a' + ((index / 26) % 26)));
	name.push_back(static_cast<char>('a' + (index % 26)));
	return name;
}

std::string JsonEscape(const std::string &s)
{
	std::string o;
	for (char c : s) {
		if (c == '"' || c == '\\') {
			o.push_back('\\');
		}
		o.push_back(c);
	}
	return o;
}

} // namespace

	int Main(int argc, char **argv)
{
	BotConfig base;
	std::string prefix = "headless";
	std::string single_account;
	std::string json_path;
	int count = 1;
	double ramp = 5.0;

	for (int i = 1; i < argc; ++i) {
		std::string a = argv[i];
		auto need = [&](const char *name) -> const char * {
			if (i + 1 >= argc) {
				std::cerr << "missing value for " << name << "\n";
				std::exit(2);
			}
			return argv[++i];
		};
		if (a == "--help" || a == "-h") {
			Usage();
			return 0;
		} else if (a == "--host") {
			base.host = need("--host");
		} else if (a == "--login-port") {
			base.login_port = std::atoi(need("--login-port"));
		} else if (a == "--world-port") {
			base.world_port = std::atoi(need("--world-port"));
		} else if (a == "--account-prefix") {
			prefix = need("--account-prefix");
		} else if (a == "--account") {
			single_account = need("--account");
		} else if (a == "--password") {
			base.password = need("--password");
		} else if (a == "--count") {
			count = std::atoi(need("--count"));
		} else if (a == "--ramp") {
			ramp = std::atof(need("--ramp"));
		} else if (a == "--duration") {
			base.duration_sec = std::atoi(need("--duration"));
		} else if (a == "--zone") {
			base.zone = need("--zone");
		} else if (a == "--zones") {
			std::string list = need("--zones");
			std::string cur;
			for (char c : list) {
				if (c == ',') {
					if (!cur.empty()) {
						base.zones.push_back(cur);
						cur.clear();
					}
				} else if (c != ' ') {
					cur.push_back(c);
				}
			}
			if (!cur.empty()) {
				base.zones.push_back(cur);
			}
		} else if (a == "--hops") {
			base.hops = std::atoi(need("--hops"));
		} else if (a == "--walk-delta") {
			base.walk_delta = static_cast<float>(std::atof(need("--walk-delta")));
		} else if (a == "--db-host") {
			base.db.host = need("--db-host");
		} else if (a == "--db-port") {
			base.db.port = std::atoi(need("--db-port"));
		} else if (a == "--db-user") {
			base.db.user = need("--db-user");
		} else if (a == "--db-password") {
			base.db.password = need("--db-password");
		} else if (a == "--db-name") {
			base.db.name = need("--db-name");
		} else if (a == "--maps-dir") {
			base.maps_dir = need("--maps-dir");
		} else if (a == "--server") {
			base.server_name = need("--server");
		} else if (a == "--json") {
			json_path = need("--json");
		} else if (a == "--who") {
			base.send_who = true;
		} else if (a == "--say") {
			base.send_say = true;
		} else if (a == "--combat") {
			base.combat.enabled = true;
		} else if (a == "--combat-radius") {
			base.combat.radius = static_cast<float>(std::atof(need("--combat-radius")));
		} else if (a == "--max-kills") {
			base.combat.max_kills = std::atoi(need("--max-kills"));
		} else if (a == "--combat-duration") {
			base.combat.duration_sec = std::atoi(need("--combat-duration"));
		} else if (a == "--verbose") {
			base.verbose = true;
		} else {
			std::cerr << "unknown argument " << a << "\n";
			Usage();
			return 2;
		}
	}

	if (base.password.empty() || count < 1) {
		Usage();
		return 2;
	}
	if (!HeadlessCryptInit()) {
		std::cerr << "failed to initialize login crypto\n";
		return 1;
	}

	std::vector<HeadlessBot *> bots;
	bots.reserve(static_cast<size_t>(count));
	int started = 0;
	auto t0 = std::chrono::steady_clock::now();
	const double ramp_interval = ramp > 0 ? 1.0 / ramp : 0;

	while (true) {
		auto now = std::chrono::steady_clock::now();
		double elapsed = std::chrono::duration<double>(now - t0).count();
		while (started < count && elapsed + 1e-6 >= started * ramp_interval) {
			BotConfig cfg = base;
			int index = started + 1;
			cfg.account = single_account.empty() ? prefix + std::to_string(index) : single_account;
			cfg.character = CharName(started);
			auto *bot = new HeadlessBot(cfg);
			bot->Start();
			bots.push_back(bot);
			++started;
			if (!single_account.empty()) {
				break;
			}
		}

		try {
			EQ::EventLoop::Get().Process();
		} catch (const std::exception &ex) {
			std::cerr << "event loop: " << ex.what() << "\n";
		}
		bool all_done = started == count;
		for (auto *bot : bots) {
			try {
				bot->Tick();
			} catch (const std::exception &ex) {
				std::cerr << "bot tick: " << ex.what() << "\n";
			}
			if (!bot->Done()) {
				all_done = false;
			}
		}
		if (all_done) {
			break;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}

	int failures = 0;
	const char *steps[] = {"login", "server_select", "world", "character", "enter_world", "zone_in", "stay", "combat", "zone_hop", "disconnect"};
	std::string json = "{\n  \"protocol\": \"Titanium\",\n  \"count\": " + std::to_string(count) + ",\n  \"steps\": {\n";
	for (size_t s = 0; s < sizeof(steps) / sizeof(steps[0]); ++s) {
		int ok = 0;
		int fail = 0;
		double ms = 0;
		for (auto *bot : bots) {
			auto it = bot->Result().steps.find(steps[s]);
			if (it == bot->Result().steps.end()) {
				continue;
			}
			if (it->second.ok) {
				++ok;
				ms += it->second.ms;
			} else {
				++fail;
			}
		}
		json += std::string("    \"") + steps[s] + "\": {\"success\": " + std::to_string(ok)
			+ ", \"fail\": " + std::to_string(fail)
			+ ", \"ms_avg\": " + std::to_string(ok ? ms / ok : 0) + "}";
		json += (s + 1 == sizeof(steps) / sizeof(steps[0])) ? "\n" : ",\n";
	}
	json += "  },\n  \"bots\": [\n";
	for (size_t i = 0; i < bots.size(); ++i) {
		const auto &r = bots[i]->Result();
		if (!r.ok) {
			++failures;
		}
		json += "    {\"account\": \"" + JsonEscape(r.account) + "\", \"character\": \"" + JsonEscape(r.character)
			+ "\", \"zone\": \"" + JsonEscape(r.zone) + "\", \"ok\": " + (r.ok ? "true" : "false")
			+ ", \"error\": \"" + JsonEscape(r.error) + "\""
			+ ", \"spawn\": {\"x\": " + std::to_string(r.spawn_x) + ", \"y\": " + std::to_string(r.spawn_y)
			+ ", \"z\": " + std::to_string(r.spawn_z) + "}"
			+ ", \"final\": {\"x\": " + std::to_string(r.final_x) + ", \"y\": " + std::to_string(r.final_y)
			+ ", \"z\": " + std::to_string(r.final_z) + "}"
			+ ", \"walk_max_dist\": " + std::to_string(r.walk_max_dist)
			+ ", \"visited_zones\": [";
		for (size_t z = 0; z < r.visited_zones.size(); ++z) {
			if (z) {
				json += ", ";
			}
			json += "\"" + JsonEscape(r.visited_zones[z]) + "\"";
		}
		json += "]";
		if (r.combat_enabled) {
			json += ", \"combat\": {\"npcs_engaged\": " + std::to_string(r.combat.npcs_engaged)
				+ ", \"kills\": " + std::to_string(r.combat.kills)
				+ ", \"damage_dealt\": " + std::to_string(r.combat.damage_dealt)
				+ ", \"died\": " + std::string(r.combat.died ? "true" : "false")
				+ ", \"anticheat_triggered\": " + std::string(r.combat.anticheat_triggered ? "true" : "false")
				+ ", \"xp_start\": " + (r.combat.have_xp_start ? std::to_string(r.combat.xp_start) : "null")
				+ ", \"xp_end\": " + (r.combat.have_xp_end ? std::to_string(r.combat.xp_end) : "null")
				+ ", \"xp_bar_start\": " + (r.combat.have_xp_bar_start ? std::to_string(r.combat.xp_bar_start) : "null")
				+ ", \"xp_bar_end\": " + (r.combat.have_xp_bar_end ? std::to_string(r.combat.xp_bar_end) : "null")
				+ ", \"engaged\": [";
			for (size_t n = 0; n < r.combat.engaged_names.size(); ++n) {
				if (n) {
					json += ", ";
				}
				json += "\"" + JsonEscape(r.combat.engaged_names[n]) + "\"";
			}
			json += "], \"anticheat_events\": [";
			for (size_t n = 0; n < r.combat.anticheat_events.size(); ++n) {
				if (n) {
					json += ", ";
				}
				json += "\"" + JsonEscape(r.combat.anticheat_events[n]) + "\"";
			}
			json += "]}";
		}
		json += "}";
		json += (i + 1 == bots.size()) ? "\n" : ",\n";
	}
	json += "  ],\n  \"ok\": " + std::string(failures == 0 ? "true" : "false") + "\n}\n";

	std::cout << json;
	if (!json_path.empty()) {
		std::ofstream out(json_path);
		out << json;
	}

	for (auto *bot : bots) {
		delete bot;
	}
	HeadlessCryptShutdown();
	return failures == 0 ? 0 : 1;
}

int main(int argc, char **argv)
{
	try {
		return Main(argc, argv);
	} catch (const std::exception &ex) {
		std::cerr << "headless_client: " << ex.what() << "\n";
		return 1;
	}
}
