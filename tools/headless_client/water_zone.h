#pragma once

#include <string>

// Optional water-map probe. EQEmu flags MQZone when a water map is loaded and
// the client is not inside a zone-line region, even if it is standing on the
// zone_points coordinate.
class WaterZoneMap {
public:
	bool Load(const std::string &maps_dir, const std::string &zone);
	bool Loaded() const { return m_loaded; }
	bool InZoneLine(float x, float y, float z) const;
	// Find a zone-line point within max_dist of (x,y,z). Returns false if none.
	bool FindZoneLineNear(float x, float y, float z, float max_dist, float &out_x, float &out_y, float &out_z) const;

private:
	bool m_loaded = false;
	int m_version = 0;
	std::string m_bytes;
};
