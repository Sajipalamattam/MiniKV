#include "TCPServer.hpp"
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
	std::string read_buffer; // Accumulates partial TCP chunks across multiple recv() calls
	char chunk[1024];        // Temporary stack buffer for each kernel read

	while (true) {
		// Blocks until at least 1 byte arrives, the client disconnects (0), or an error occurs (< 0)
		int bytes_received = recv(client_socket, chunk, sizeof(chunk), 0);
		if (bytes_received <= 0) {
			// 0 = graceful client disconnect (FIN); SOCKET_ERROR (-1) = reset or network error
			break;
		}

		// Append only the exact number of bytes read (chunk is raw bytes, not null-terminated)
		read_buffer.append(chunk, bytes_received);

		// Delimiter framing loop: use 'while' (not 'if') because a single recv() can deliver
		// multiple pipelined commands at once (e.g., "SET a 1\nGET a\n").
		size_t newline_pos = std::string::npos;  //npos=no position, Because size_t cannot hold -1 to signal "not found," std::string::npos is defined as the largest possible size_t number (typically 18446744073709551615 on 64-bit Windows), which no real string will ever reach.
		while ((newline_pos = read_buffer.find('\n')) != std::string::npos) {
			// Extract one complete command up to '\n'
			std::string line = read_buffer.substr(0, newline_pos);

			// Erase the processed command AND the '\n' from the front of the buffer,
			// leaving any incomplete trailing bytes intact for the next recv()
			read_buffer.erase(0, newline_pos + 1);

			// Strip trailing '\r' so Windows clients sending CRLF ("\r\n") don't
			// leave a stray '\r' attached to keys or values
			if (!line.empty() && line.back() == '\r') {
				line.pop_back();
			}

			// Ignore blank lines (such as pressing Enter twice in telnet)
			if (line.empty()) {
				continue;
			}

			// Execute the command against KVStore and append '\n' as the reply delimiter
			std::string response = executeCommand(line) + "\n";

			// Send the full response; if the client disconnected mid-send, clean up and exit
			if (!sendAll(client_socket, response)) {
				closesocket(client_socket);
				return;
			}
		}
	}

	// Always release the OS socket handle before the worker thread exits to prevent handle leaks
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

std::string TCPServer::executeCommand(const std::string& line) {
	std::istringstream iss(line);
	std::string cmd;
	iss >> cmd;

	if (cmd.empty()) {
		return "ERR empty command";
	}

	// Normalize command keyword to uppercase so "get foo" and "GET foo" both work
	std::transform(cmd.begin(), cmd.end(), cmd.begin(),
		[](unsigned char c) { return static_cast<char>(std::toupper(c)); });

	if (cmd == "PING") {
		return "PONG";
	}
	else if (cmd == "SET") {
		std::string key;
		if (!(iss >> key)) {
			return "ERR wrong number of arguments for 'SET'";
		}

		// Consume leading whitespace, then read the rest of the line so values with spaces
		// (e.g., "SET msg hello world") stay intact instead of cutting off at "hello"
		std::string value;
		std::getline(iss >> std::ws, value);
		if (value.empty()) {
			return "ERR wrong number of arguments for 'SET'";
		}

		db_.set(key, value);
		return "OK";
	}
	else if (cmd == "GET") {
		std::string key;
		if (!(iss >> key)) {
			return "ERR wrong number of arguments for 'GET'";
		}

		auto val = db_.get(key);
		return val.has_value() ? *val : "(nil)";
	}
	else if (cmd == "DEL") {
		std::string key;
		if (!(iss >> key)) {
			return "ERR wrong number of arguments for 'DEL'";
		}

		// Match this method name to your KVStore.hpp (e.g., del() or remove())
		return db_.del(key) ? "1" : "0";
	}
	else if (cmd == "EXPIRE") {
		std::string key;
		int seconds = 0;
		if (!(iss >> key >> seconds)) {
			return "ERR wrong number of arguments or invalid timeout for 'EXPIRE'";
		}

		return db_.expire(key, seconds) ? "1" : "0";
	}
	else if (cmd == "TTL") {
		std::string key;
		if (!(iss >> key)) {
			return "ERR wrong number of arguments for 'TTL'";
		}

		auto remaining = db_.ttl(key);
		return remaining.has_value() ? std::to_string(*remaining) : "-2";
	}
	else if (cmd == "SIZE") {
		return std::to_string(db_.size());
	}

	return "ERR unknown command '" + cmd + "'";
}
