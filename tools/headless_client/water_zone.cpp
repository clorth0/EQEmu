#include "water_zone.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

namespace {

#pragma pack(push, 1)
struct ZbspNode {
	int32_t node_number;
	float normal[3];
	float splitdistance;
	int32_t region;
	int32_t special;
	int32_t left;
	int32_t right;
};
#pragma pack(pop)

constexpr int kRegionZoneLine = 3;

int V1Region(const ZbspNode *nodes, int node_number, float x, float y, float z)
{
	// WaterMapV1 swaps y/x before the BSP walk.
	const float lx = y;
	const float ly = x;
	const float lz = z;
	for (int guard = 0; guard < 20000; ++guard) {
		if (node_number <= 0) {
			return 0;
		}
		const ZbspNode &n = nodes[node_number - 1];
		if (n.left == 0 && n.right == 0) {
			return n.special;
		}
		const float dist = lx * n.normal[0] + ly * n.normal[1] + lz * n.normal[2] + n.splitdistance;
		if (dist == 0.0f) {
			return 0;
		}
		if (dist > 0.0f) {
			if (n.left == 0) {
				return 0;
			}
			node_number = n.left;
		} else {
			if (n.right == 0) {
				return 0;
			}
			node_number = n.right;
		}
	}
	return 0;
}

} // namespace

bool WaterZoneMap::Load(const std::string &maps_dir, const std::string &zone)
{
	m_loaded = false;
	m_bytes.clear();
	m_version = 0;
	if (maps_dir.empty() || zone.empty()) {
		return false;
	}
	const std::string path = maps_dir + "/water/" + zone + ".wtr";
	std::ifstream in(path, std::ios::binary);
	if (!in) {
		return false;
	}
	m_bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	if (m_bytes.size() < 18 || std::memcmp(m_bytes.data(), "EQEMUWATER", 10) != 0) {
		m_bytes.clear();
		return false;
	}
	std::memcpy(&m_version, m_bytes.data() + 10, 4);
	if (m_version != 1) {
		// V2 maps are uncommon on Classic zones; leave unloaded so the client
		// falls back to the zone_points coordinate.
		m_bytes.clear();
		return false;
	}
	m_loaded = true;
	return true;
}

bool WaterZoneMap::InZoneLine(float x, float y, float z) const
{
	if (!m_loaded || m_version != 1 || m_bytes.size() < 18) {
		return false;
	}
	uint32_t count = 0;
	std::memcpy(&count, m_bytes.data() + 14, 4);
	if (18 + count * sizeof(ZbspNode) > m_bytes.size()) {
		return false;
	}
	const auto *nodes = reinterpret_cast<const ZbspNode *>(m_bytes.data() + 18);
	return V1Region(nodes, 1, x, y, z) == kRegionZoneLine;
}

bool WaterZoneMap::FindZoneLineNear(float x, float y, float z, float max_dist, float &out_x, float &out_y, float &out_z) const
{
	if (InZoneLine(x, y, z)) {
		out_x = x;
		out_y = y;
		out_z = z;
		return true;
	}
	bool found = false;
	float best = max_dist * max_dist;
	for (float dx = -max_dist; dx <= max_dist; dx += 4.0f) {
		for (float dy = -max_dist; dy <= max_dist; dy += 4.0f) {
			for (float dz = -20.0f; dz <= 40.0f; dz += 4.0f) {
				const float d2 = dx * dx + dy * dy + dz * dz;
				if (d2 > best) {
					continue;
				}
				if (InZoneLine(x + dx, y + dy, z + dz)) {
					best = d2;
					out_x = x + dx;
					out_y = y + dy;
					out_z = z + dz;
					found = true;
				}
			}
		}
	}
	return found;
}
