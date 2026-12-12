#pragma once 

#include<winsock2.h>  //core socket functions
#include<ws2tcpip.h> // provides modern TCP/IP functions, IPv6 support, and IP address conversion utilities
#include<string>
#include "KVStore.hpp"
#include "ThreadPool.hpp"
#include <vector>

#pragma comment(lib, "ws2_32.lib") // automatically tells the Microsoft Visual C++ (MSVC) linker to link the Windows Sockets library (ws2_32.lib) directly from your C++ code

class TCPServer {
public:
	TCPServer(KVStore& db, ThreadPool& thread, int port);
	~TCPServer();
	void start();
private:
	void handleClient(SOCKET client_socket);
	std::string executeCommand(const std::vector<std::string>& args);
	bool sendAll(SOCKET sock, const std::string& data);
	KVStore& db_;
	ThreadPool& pool_;
	int port_;
	SOCKET server_socket_ = INVALID_SOCKET;
	bool wsa_initialized_ = false; //tracks whether WSAStartup succeeded so ~TCPServer() only calls WSACleanup() when safe
};
