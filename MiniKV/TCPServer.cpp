#include "TCPServer.hpp"
#include "RESP.hpp"
#include <iostream>
#include <sstream>
#include <algorithm>
#include <cctype>


TCPServer::TCPServer(KVStore& db, ThreadPool& pool, int port) :db_(db), pool_(pool), port_(port) {
}

TCPServer::~TCPServer() {
	if (server_socket_ != INVALID_SOCKET) {
		closesocket(server_socket_); //close the window socket, as socket is open
	}
	if (wsa_initialized_ == true) {
		WSACleanup();     //tells Windows you are completely done using networking so it can unload that library and free its resources.
	}
}

void TCPServer::start() {
	// 1. Initialize Winsock (version 2.2)
	// Unlike other Winsock calls, WSAStartup returns the error code directly on failure.
	WSADATA wsaData;  //WSADATA is a C structure that holds details about Windows' networking implementation
	int wsaResult = WSAStartup(MAKEWORD(2, 2), &wsaData);  //MAKEWORD(2, 2)=Version 2.2
	if (wsaResult != 0) {
		std::cerr << "WSAStartup failed with error: " << wsaResult << "\n";
		return;
	}
	wsa_initialized_ = true; // Flag so ~TCPServer() knows WSACleanup() is safe to call

	// 2. Create the listening socket
	// AF_INET = IPv4, SOCK_STREAM = TCP byte stream, 0 = default transport protocol (TCP)
	server_socket_ = socket(AF_INET, SOCK_STREAM, 0);
	if (server_socket_ == INVALID_SOCKET) {
		std::cerr << "Socket creation failed. Error: " << WSAGetLastError() << "\n";
		return;
	}

	// 3. Configure the server address struct
	// Zero-initialize ({}) so unused padding bytes (sin_zero) are cleared.
	sockaddr_in addr{};
	addr.sin_family = AF_INET;                // IPv4
	addr.sin_addr.s_addr = htonl(INADDR_ANY); // Bind to all local interfaces (0.0.0.0)
	addr.sin_port = htons(port_);             // Convert port from little-endian host to big-endian network order

	// 4. Bind the socket to the port and start listening
	// Cast sockaddr_in* to the generic C sockaddr* expected by the Winsock API.
	if (bind(server_socket_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
		std::cerr << "Bind failed. Error: " << WSAGetLastError() << "\n";
		return;
	}

	// SOMAXCONN lets the OS set the maximum pending connection queue length.
	if (listen(server_socket_, SOMAXCONN) == SOCKET_ERROR) {
		std::cerr << "Listen failed. Error: " << WSAGetLastError() << "\n";
		return;
	}

	std::cout << "MiniKV server listening on port " << port_ << "...\n";

	// 5. Accept Loop: continuously accept incoming clients and hand them to the ThreadPool
	while (true) {
		// Blocks until a client completes the 3-way handshake; returns a dedicated socket for that client
		SOCKET client_socket = accept(server_socket_, nullptr, nullptr);
		if (client_socket == INVALID_SOCKET) {
			std::cerr << "Accept failed. Error: " << WSAGetLastError() << "\n";
			continue; // Log the failed attempt and keep accepting other clients
		}

		// Queue client handling on a worker thread so the accept loop immediately returns to accept()
		pool_.enqueue([this, client_socket]() {
			handleClient(client_socket);
			});
	}

}

void TCPServer::handleClient(SOCKET client_socket) {
	std::string read_buffer;
	char chunk[1024];

	while (true) {
		int bytes_received = recv(client_socket, chunk, sizeof(chunk), 0);
		if (bytes_received <= 0) {
			break;
		}

		read_buffer.append(chunk, bytes_received);

		bool keep_alive = true;
		while (!read_buffer.empty()) {
			RESP::ParseResult parsed = RESP::ParseCommand(read_buffer);

			if (parsed.status == RESP::Status::Incomplete) {
				break;
			}
			if (parsed.status == RESP::Status::Error) {
				sendAll(client_socket, RESP::error(parsed.error_message));
				keep_alive = false;
				break;
			}

			read_buffer.erase(0, parsed.bytes_consumed);
			if (parsed.args.empty()) {
				continue;
			}

			std::string response = executeCommand(parsed.args);
			if (!sendAll(client_socket, response)) {
				keep_alive = false;
				break;
			}
		}

		if (!keep_alive) {
			break;
		}
	}

	closesocket(client_socket);
}


//keeps handing pieces of your message to Windows until the entire reply is safely loaded into the operating system's "Outbox,"
//rather than stopping early if that Outbox temporarily runs out of space.
bool TCPServer::sendAll(SOCKET sock, const std::string& data) {
	size_t total_sent = 0;

	// TCP send() is not guaranteed to accept the entire buffer in one call if kernel
	// send buffers are nearly full. Loop until every byte has been queued.
	while (total_sent < data.size()) {
		int sent = send(
			sock,
			data.data() + total_sent,                   // Advance pointer past already-sent bytes
			static_cast<int>(data.size() - total_sent), // Remaining bytes to send
			0
		);

		if (sent == SOCKET_ERROR || sent == 0) {
			return false; // Connection broke or closed before full reply was sent
		}

		total_sent += static_cast<size_t>(sent);
	}

	return true;
}

std::string TCPServer::executeCommand(const std::vector<std::string>& args) {
	if (args.empty()) {
		return RESP::error("ERR empty command");
	}

	std::string cmd = args[0];
	std::transform(cmd.begin(), cmd.end(), cmd.begin(),
		[](unsigned char c) { return static_cast<char>(std::toupper(c)); });

	if (cmd == "PING") {
		if (args.size() == 1) {
			return RESP::simpleString("PONG");
		}
		if (args.size() == 2) {
			return RESP::bulkString(args[1]);
		}
		return RESP::error("ERR wrong number of arguments for 'ping' command");
	}
	else if (cmd == "COMMAND") {
		// Sent automatically by redis-cli on startup; returning an empty RESP array lets it connect cleanly
		return "*0\r\n";
	}
	else if (cmd == "SET") {
		if (args.size() != 3) {
			return RESP::error("ERR wrong number of arguments for 'set' command");
		}
		db_.set(args[1], args[2]);
		return RESP::simpleString("OK");
	}
	else if (cmd == "GET") {
		if (args.size() != 2) {
			return RESP::error("ERR wrong number of arguments for 'get' command");
		}
		auto val = db_.get(args[1]);
		return val.has_value() ? RESP::bulkString(*val) : RESP::nullBulkString();
	}
	else if (cmd == "DEL") {
		if (args.size() != 2) {
			return RESP::error("ERR wrong number of arguments for 'del' command");
		}
		return RESP::integer(db_.del(args[1]) ? 1 : 0);
	}
	else if (cmd == "EXPIRE") {
		if (args.size() != 3) {
			return RESP::error("ERR wrong number of arguments for 'expire' command");
		}
		try {
			size_t pos = 0;
			int seconds = std::stoi(args[2], &pos);
			if (pos != args[2].size()) {
				return RESP::error("ERR value is not an integer or out of range");
			}
			return RESP::integer(db_.expire(args[1], seconds) ? 1 : 0);
		}
		catch (...) {
			return RESP::error("ERR value is not an integer or out of range");
		}
	}
	else if (cmd == "TTL") {
		if (args.size() != 2) {
			return RESP::error("ERR wrong number of arguments for 'ttl' command");
		}
		auto remaining = db_.ttl(args[1]);
		return RESP::integer(remaining.has_value() ? *remaining : -2);
	}
	else if (cmd == "SIZE") {
		if (args.size() != 1) {
			return RESP::error("ERR wrong number of arguments for 'size' command");
		}
		return RESP::integer(static_cast<long long>(db_.size()));
	}

	return RESP::error("ERR unknown command '" + cmd + "'");
}
