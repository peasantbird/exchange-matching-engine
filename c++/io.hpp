// This file contains definitions used by the provided I/O code.
// There should be no need to modify this file.

#pragma once

#include "order_structs.hpp"

#include <mutex>
#include <utility>
#include <cstdint>
#include <iostream>

enum CommandType
{
	input_buy = 'B',
	input_sell = 'S',
	input_cancel = 'C'
};

struct ClientCommand
{
	CommandType type;
	uint32_t order_id;
	uint32_t price;
	uint32_t count;
	char instrument[9];
};

enum class ReadResult
{
	Success,
	EndOfFile,
	Error
};

struct ClientConnection
{
	~ClientConnection() { this->freeHandle(); }
	explicit ClientConnection(int handle) : m_handle(handle) {}

	ClientConnection(ClientConnection &&other) : m_handle(std::exchange(other.m_handle, -1)) {}
	ClientConnection &operator=(ClientConnection &&other)
	{
		if (&other == this)
			return *this;

		this->freeHandle();
		m_handle = std::exchange(other.m_handle, -1);

		return *this;
	}

	ClientConnection(const ClientConnection &) = delete;
	ClientConnection &operator=(const ClientConnection &) = delete;

	ReadResult readInput(ClientCommand &read_into);

private:
	int m_handle;
	void freeHandle();
};

// An implementation of std::osyncstream{std::cout}
// std::osyncstream would work but badly supported right now
struct SyncCout
{
	static std::mutex mut;
	std::scoped_lock<std::mutex> lock{SyncCout::mut};

	template <typename T>
	friend const SyncCout &operator<<(const SyncCout &s, T &&v)
	{
		std::cout << std::forward<T>(v);
		return s;
	}

	friend const SyncCout &operator<<(const SyncCout &s, std::ostream &(*f)(std::ostream &))
	{
		std::cout << f;
		return s;
	}
};

// An implementation of std::osyncstream{std::cerr}
// std::osyncstream would work but badly supported right now
struct SyncCerr
{
	static std::mutex mut;
	std::scoped_lock<std::mutex> lock{SyncCerr::mut};

	template <typename T>
	friend const SyncCerr &operator<<(const SyncCerr &s, T &&v)
	{
		std::cerr << std::forward<T>(v);
		return s;
	}

	friend const SyncCerr &operator<<(const SyncCerr &s, std::ostream &(*f)(std::ostream &))
	{
		std::cerr << f;
		return s;
	}
};

class Output
{
public:
	inline static void
	OrderAdded(const OrderAdded &order)
	{
		SyncCout()
			<< (order.is_sell_side ? "S " : "B ") //
			<< order.id << " "					  //
			<< order.symbol << " "				  //
			<< order.price << " "				  //
			<< order.count << " "				  //
			<< order.output_timestamp			  //
			<< std::endl;
	}

	inline static void OrderExecuted(const OrderExecuted &order)
	{
		SyncCout()
			<< "E "						 //
			<< order.resting_id << " "	 //
			<< order.new_id << " "		 //
			<< order.execution_id << " " //
			<< order.price << " "		 //
			<< order.count << " "		 //
			<< order.output_timestamp	 //
			<< std::endl;
	}

	inline static void OrderDeleted(const OrderDeleted &order)
	{
		SyncCout()
			<< "X "									 //
			<< order.id << " "						 //
			<< (order.cancel_accepted ? "A " : "R ") //
			<< order.output_timestamp				 //
			<< std::endl;
	}
};
