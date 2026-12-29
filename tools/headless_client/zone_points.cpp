#include "zone_points.h"

#include <cctype>
#include <cstdlib>
#include <mysql.h>

namespace {

bool SafeZoneName(const std::string &zone)
{
	if (zone.empty() || zone.size() > 32) {
		return false;
	}
	for (unsigned char c : zone) {
		if (!std::isalnum(c) && c != '_') {
			return false;
		}
	}
	return true;
}

} // namespace

bool LoadZonePoints(
	const ZonePointDb &db,
	const std::string &zone,
	uint16_t target_zone_id,
	std::vector<ZonePointTarget> &out,
	std::string &error
)
{
	out.clear();
	if (db.user.empty() || db.name.empty()) {
		error = "zone_points lookup needs --db-user and --db-name";
		return false;
	}
	if (!SafeZoneName(zone)) {
		error = "invalid zone short name for zone_points lookup";
		return false;
	}

	MYSQL *mysql = mysql_init(nullptr);
	if (!mysql) {
		error = "mysql_init failed";
		return false;
	}
	// Match EQEmu DBcore: the private harness MariaDB does not offer TLS.
	int ssl_off = 0;
	mysql_options(mysql, MYSQL_OPT_SSL_ENFORCE, &ssl_off);
	mysql_options(mysql, MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &ssl_off);
	if (!mysql_real_connect(
			mysql,
			db.host.c_str(),
			db.user.c_str(),
			db.password.c_str(),
			db.name.c_str(),
			static_cast<unsigned int>(db.port),
			nullptr,
			0)) {
		error = std::string("zone_points connect failed: ") + mysql_error(mysql);
		mysql_close(mysql);
		return false;
	}

	// Titanium client_version_mask bit is 0x2. Skip virtual points.
	std::string query =
		"SELECT x, y, z, buffer, width, height FROM zone_points WHERE zone = '" + zone
		+ "' AND target_zone_id = " + std::to_string(target_zone_id)
		+ " AND (version = 0 OR version = -1) AND is_virtual = 0"
		+ " AND (client_version_mask & 2) <> 0";
	if (mysql_query(mysql, query.c_str()) != 0) {
		error = std::string("zone_points query failed: ") + mysql_error(mysql);
		mysql_close(mysql);
		return false;
	}
	MYSQL_RES *res = mysql_store_result(mysql);
	if (!res) {
		error = "zone_points query returned no result";
		mysql_close(mysql);
		return false;
	}
	MYSQL_ROW row;
	while ((row = mysql_fetch_row(res)) != nullptr) {
		ZonePointTarget zp;
		zp.x = row[0] ? std::strtof(row[0], nullptr) : 0;
		zp.y = row[1] ? std::strtof(row[1], nullptr) : 0;
		zp.z = row[2] ? std::strtof(row[2], nullptr) : 0;
		zp.buffer = row[3] ? std::strtof(row[3], nullptr) : 0;
		zp.width = row[4] ? std::atoi(row[4]) : 0;
		zp.height = row[5] ? std::atoi(row[5]) : 0;
		zp.wildcard = (zp.x >= 999999.0f || zp.x <= -999999.0f) && (zp.y >= 999999.0f || zp.y <= -999999.0f);
		// Dummy 0,0,0 rows are not usable walk targets.
		if (!zp.wildcard && zp.x == 0 && zp.y == 0 && zp.z == 0) {
			continue;
		}
		out.push_back(zp);
	}
	mysql_free_result(res);
	mysql_close(mysql);
	if (out.empty()) {
		error = "no zone_points from " + zone + " to zone id " + std::to_string(target_zone_id);
		return false;
	}
	return true;
}
