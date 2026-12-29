#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct ZonePointTarget {
	float x = 0;
	float y = 0;
	float z = 0;
	float buffer = 0;
	int width = 0;
	int height = 0;
	bool wildcard = false; // x/y of ±999999: server treats distance as 0
};

struct ZonePointDb {
	std::string host = "127.0.0.1";
	int port = 3306;
	std::string user;
	std::string password;
	std::string name;
};

// Load zone_points rows in `zone` whose target_zone_id is `target_zone_id`.
// Filters to Titanium client_version_mask and skips virtual points.
bool LoadZonePoints(
	const ZonePointDb &db,
	const std::string &zone,
	uint16_t target_zone_id,
	std::vector<ZonePointTarget> &out,
	std::string &error
);
