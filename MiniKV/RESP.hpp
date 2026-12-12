#pragma once

#include<string>
#include<string_view>
#include<vector>
#include<cstddef>


namespace RESP {

	// Three-state outcome so TCPServer knows whether to execute, wait for more TCP bytes, or drop a bad client
	enum class Status {
		Complete,
		Incomplete,
		Error
	};

	struct ParseResult {
		Status status = Status::Incomplete;
		std::vector<std::string> args;
		size_t bytes_consumed = 0;
		std::string error_message;
	};

	// Parses one RESP2 Array command (or inline plain-text line) from the front of buffer.
	// Does NOT mutate buffer; caller erases `bytes_consumed` only when status == Status::Complete.
	ParseResult ParseCommand(std::string_view buffer);

	// RESP2 Response Serializers (Server -> Client)
	std::string simpleString(std::string_view str); // +OK\r\n
	std::string error(std::string_view msg);        // -ERR ...\r\n
	std::string integer(long long value);           // :1\r\n
	std::string bulkString(std::string_view str);   // $5\r\nhello\r\n
	std::string nullBulkString();                   // $-1\r\n
}