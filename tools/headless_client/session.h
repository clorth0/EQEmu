#pragma once

#include "common/net/reliable_stream_connection.h"

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

struct AppPacket {
	uint16_t opcode = 0;
	std::vector<char> payload;
};

// One outbound EQ reliable-UDP session. Each instance binds its own local port
// so concurrent bots are distinct clients to the server.
class HeadlessSession {
public:
	HeadlessSession();
	~HeadlessSession();

	HeadlessSession(const HeadlessSession &) = delete;
	HeadlessSession &operator=(const HeadlessSession &) = delete;

	bool Connect(const std::string &host, int port);
	void Close();
	bool Connected() const;
	bool Closed() const;
	void Send(uint16_t opcode, const void *payload, size_t size);
	bool Pop(AppPacket &out);
	const std::string &Error() const { return m_error; }

private:
	std::unique_ptr<EQ::Net::ReliableStreamConnectionManager> m_mgr;
	std::shared_ptr<EQ::Net::ReliableStreamConnection> m_conn;
	std::deque<AppPacket> m_inbox;
	std::string m_error;
	bool m_closed = false;
};
