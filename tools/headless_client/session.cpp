#include "session.h"

#include <arpa/inet.h>
#include <netdb.h>

#include <cstdio>
#include <cstring>

namespace {

bool ResolveIPv4(const std::string &host, std::string &out)
{
	in_addr addr{};
	if (inet_pton(AF_INET, host.c_str(), &addr) == 1) {
		out = host;
		return true;
	}

	addrinfo hints{};
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_DGRAM;
	addrinfo *res = nullptr;
	if (getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || !res) {
		return false;
	}
	char buf[INET_ADDRSTRLEN] = {0};
	auto *sin = reinterpret_cast<sockaddr_in *>(res->ai_addr);
	inet_ntop(AF_INET, &sin->sin_addr, buf, sizeof(buf));
	freeaddrinfo(res);
	out = buf;
	return !out.empty();
}

} // namespace

HeadlessSession::HeadlessSession() = default;

HeadlessSession::~HeadlessSession()
{
	Close();
	m_conn.reset();
	m_mgr.reset();
}

bool HeadlessSession::Connect(const std::string &host, int port)
{
	Close();
	m_conn.reset();
	m_mgr.reset();
	m_inbox.clear();
	m_error.clear();
	m_closed = false;

	std::string ip;
	if (!ResolveIPv4(host, ip)) {
		m_error = "could not resolve host " + host;
		return false;
	}

	EQ::Net::ReliableStreamConnectionManagerOptions opts;
	opts.port = 0;
	opts.crc_length = 2;
	// Flush each application packet on its own. The reliable stream combines
	// held packets into a 512-byte buffer, and a Titanium login or spawn packet
	// plus another packet overflows that buffer.
	opts.hold_length_ms = 0;
	opts.hold_size = 1;
	m_mgr = std::make_unique<EQ::Net::ReliableStreamConnectionManager>(opts);
	m_mgr->OnNewConnection([this](std::shared_ptr<EQ::Net::ReliableStreamConnection> conn) {
		m_conn = std::move(conn);
	});
	m_mgr->OnConnectionStateChange(
		[this](std::shared_ptr<EQ::Net::ReliableStreamConnection>, EQ::Net::DbProtocolStatus, EQ::Net::DbProtocolStatus to) {
			if (to == EQ::Net::StatusDisconnected) {
				m_closed = true;
			}
		}
	);
	m_mgr->OnPacketRecv([this](std::shared_ptr<EQ::Net::ReliableStreamConnection>, const EQ::Net::Packet &p) {
		if (p.Length() < 2) {
			return;
		}
		AppPacket app;
		app.opcode = p.GetUInt16(0);
		if (p.Length() > 2) {
			const char *data = static_cast<const char *>(p.Data());
			app.payload.assign(data + 2, data + p.Length());
		}
		m_inbox.push_back(std::move(app));
	});
	m_mgr->OnErrorMessage([this](const std::string &msg) {
		m_error = msg;
	});
	m_mgr->Connect(ip, port);
	return true;
}

void HeadlessSession::Close()
{
	if (m_conn && m_conn->GetStatus() != EQ::Net::StatusDisconnected && m_conn->GetStatus() != EQ::Net::StatusDisconnecting) {
		m_conn->Close();
	}
}

bool HeadlessSession::Connected() const
{
	return m_conn && m_conn->GetStatus() == EQ::Net::StatusConnected;
}

bool HeadlessSession::Closed() const
{
	if (m_closed) {
		return true;
	}
	if (!m_conn) {
		return false;
	}
	auto st = m_conn->GetStatus();
	return st == EQ::Net::StatusDisconnected || st == EQ::Net::StatusDisconnecting;
}

void HeadlessSession::Send(uint16_t opcode, const void *payload, size_t size)
{
	if (!m_conn || m_conn->GetStatus() != EQ::Net::StatusConnected) {
		return;
	}
	EQ::Net::DynamicPacket p;
	p.Resize(2 + size);
	p.PutUInt16(0, opcode);
	if (size && payload) {
		p.PutData(2, const_cast<void *>(payload), size);
	}
	try {
		m_conn->QueuePacket(p);
	} catch (const std::exception &ex) {
		m_error = ex.what();
		std::fprintf(stderr, "send opcode 0x%04x size %zu failed: %s\n", opcode, size, ex.what());
	}
}

bool HeadlessSession::Pop(AppPacket &out)
{
	if (m_inbox.empty()) {
		return false;
	}
	out = std::move(m_inbox.front());
	m_inbox.pop_front();
	return true;
}
