#include <iostream>
#include <memory>
#include <mutex>
#include <thread>
#include <functional>
#include <bits/stdc++.h>

#include "io.hpp"
#include "engine.hpp"
#include "order_structs.hpp"

using namespace std;

typedef long long ll;
typedef tuple<uint32_t, uint32_t, uint32_t, uint32_t> tiiii;

bool buy_comparator(uint32_t p1, uint32_t p2)
{
	if (p1 == 0)
		return true;
	if (p2 == 0)
		return false;

	return p1 > p2;
}

bool sell_comparator(uint32_t p1, uint32_t p2)
{
	if (p1 == 0)
		return true;
	if (p2 == 0)
		return false;

	return p1 < p2;
}

class ConcurrentLinkedListNode
{
public:
	ConcurrentLinkedListNode *prev, *next;
	tiiii val;

	std::recursive_mutex lock;

	ConcurrentLinkedListNode(tiiii val, ConcurrentLinkedListNode *prev, ConcurrentLinkedListNode *next)
		: prev(prev), next(next), val(val) {}
};

class ConcurrentLinkedList
{
private:
	std::function<bool(uint32_t, uint32_t)> more_attractive;
	ConcurrentLinkedListNode *sentinel;

public:
	ConcurrentLinkedList(std::function<bool(uint32_t, uint32_t)> f)
		: more_attractive(f),
		  sentinel(new ConcurrentLinkedListNode({0, 0, 0, 0}, nullptr, nullptr))
	{
		sentinel->next = sentinel;
		sentinel->prev = sentinel;
	}

	pair<uint32_t, vector<OrderExecuted>> execute(uint32_t order_id, uint32_t price, uint32_t count)
	{
		vector<OrderExecuted> executions;

		sentinel->lock.lock();
		sentinel->prev->lock.lock();
		while (count > 0 && std::get<0>(sentinel->prev->val) != 0 &&
			   (price == std::get<0>(sentinel->prev->val) || more_attractive(std::get<0>(sentinel->prev->val), price)))
		{
			auto [resting_price, resting_count, resting_order_id, resting_execution_id] = sentinel->prev->val;
			int qty_executed = min(resting_count, count);
			count -= qty_executed;
			executions.emplace_back(resting_order_id, order_id, resting_execution_id, resting_price, qty_executed, getCurrentTimestamp());
			sentinel->prev->val = {resting_price, resting_count - qty_executed, resting_order_id, ++resting_execution_id};

			if (std::get<1>(sentinel->prev->val) == 0)
			{
				auto node_to_delete = sentinel->prev;
				sentinel->prev->prev->lock.lock();
				sentinel->prev = sentinel->prev->prev;
				sentinel->prev->next = sentinel;
				node_to_delete->lock.unlock();
				delete node_to_delete;
			}
		}

		sentinel->lock.unlock();
		sentinel->prev->lock.unlock();

		return {count, executions};
	}

	intmax_t add(uint32_t order_id, uint32_t price, uint32_t count)
	{
		tiiii new_order_info = {price, count, order_id, 1};

		auto cur_node = sentinel;
		cur_node->lock.lock();
		cur_node->next->lock.lock();

		// If we're trying to acquire sentinel->lock or sentinel->prev->lock but someone else has it, just reset
		while (more_attractive(price, std::get<0>(cur_node->next->val)))
		{
			while (!cur_node->next->next->lock.try_lock())
			{
				auto attempted_node = cur_node->next->next;
				if (attempted_node == sentinel || attempted_node == sentinel->prev)
				{
					cur_node->next->lock.unlock();
					cur_node->lock.unlock();

					// give up and retry
					return add(order_id, price, count);
				}
			}
			cur_node = cur_node->next;
			cur_node->prev->lock.unlock();
		}

		auto *new_node = new ConcurrentLinkedListNode(new_order_info, cur_node, cur_node->next);
		cur_node->next->prev = new_node;
		cur_node->next = new_node;
		cur_node->next->next->lock.unlock();
		cur_node->lock.unlock();

		return getCurrentTimestamp();
	}

	bool cancel(uint32_t order_id)
	{
		auto cur_node = sentinel;
		cur_node->lock.lock();
		cur_node->next->lock.lock();
		cur_node->next->next->lock.lock();

		// If we're trying to acquire sentinel->lock or sentinel->prev->lock but someone else has it, just reset
		while (std::get<2>(cur_node->next->val) != order_id)
		{
			if (cur_node->next->next == sentinel)
			{
				break;
			}
			while (!cur_node->next->next->next->lock.try_lock())
			{
				auto attempted_node = cur_node->next->next->next;
				if (attempted_node == sentinel || attempted_node == sentinel->prev)
				{
					cur_node->next->next->lock.unlock();
					cur_node->next->lock.unlock();
					cur_node->lock.unlock();

					// give up and retry
					return cancel(order_id);
				}
			}
			cur_node = cur_node->next;
			cur_node->prev->lock.unlock();
		}

		if (std::get<2>(cur_node->next->val) == order_id)
		{
			auto *node_to_delete = cur_node->next;
			cur_node->next->next->prev = cur_node;
			cur_node->next = cur_node->next->next;
			node_to_delete->lock.unlock();
			delete node_to_delete;

			cur_node->next->lock.unlock();
			cur_node->lock.unlock();
			return true;
		}

		cur_node->next->next->lock.unlock();
		cur_node->next->lock.unlock();
		cur_node->lock.unlock();
		return false;
	}
};

class TradeLock
{
private:
	std::mutex mtx;
	std::condition_variable_any cv;
	int active_trades = 0;
	bool is_buying = true;

public:
	void buy()
	{
		std::unique_lock<std::mutex> lock(mtx);
		while (!cv.wait_for(lock, std::chrono::milliseconds(50), [&]
							{ return (active_trades == 0 || is_buying); }))
			;
		++active_trades;
		is_buying = true;
	}

	void done_buying()
	{
		std::unique_lock<std::mutex> lock(mtx);
		--active_trades;
		if (active_trades == 0)
		{
			cv.notify_all();
		}
	}

	void sell()
	{
		std::unique_lock<std::mutex> lock(mtx);
		while (!cv.wait_for(lock, std::chrono::milliseconds(50), [&]
							{ return (active_trades == 0 || !is_buying); }))
			;
		++active_trades;
		is_buying = false;
	}

	void done_selling()
	{
		std::unique_lock<std::mutex> lock(mtx);
		--active_trades;
		if (active_trades == 0)
		{
			cv.notify_all();
		}
	}
};

class OrderBook
{
private:
	string instrument_name;
	// tiiii {price, count, order_id, execution_id}
	ConcurrentLinkedList buy_orders, sell_orders;
	TradeLock trade_lock;

public:
	OrderBook() : instrument_name(""), buy_orders(ConcurrentLinkedList(buy_comparator)), sell_orders(ConcurrentLinkedList(sell_comparator)) {}
	OrderBook(string instrument_name)
		: instrument_name(instrument_name),
		  buy_orders(ConcurrentLinkedList(buy_comparator)),
		  sell_orders(ConcurrentLinkedList(sell_comparator)) {}

	tuple<vector<OrderAdded>, vector<OrderExecuted>> handle_buy(uint32_t order_id, uint32_t price, uint32_t count)
	{
		vector<OrderAdded> orders_added;

		trade_lock.buy();

		auto [remaining_count, orders_executed] = sell_orders.execute(order_id, price, count);
		if (remaining_count > 0)
		{
			auto timestamp = buy_orders.add(order_id, price, remaining_count);
			orders_added.push_back({order_id, instrument_name.c_str(), price, remaining_count, false, timestamp});
		}

		trade_lock.done_buying();

		return {orders_added, orders_executed};
	}

	tuple<vector<OrderAdded>, vector<OrderExecuted>> handle_sell(uint32_t order_id, uint32_t price, uint32_t count)
	{
		vector<OrderAdded> orders_added;
		trade_lock.sell();
		auto [remaining_count, orders_executed] = buy_orders.execute(order_id, price, count);
		if (remaining_count > 0)
		{
			auto timestamp = sell_orders.add(order_id, price, remaining_count);
			orders_added.push_back({order_id, instrument_name.c_str(), price, remaining_count, true, timestamp});
		}

		trade_lock.done_selling();

		return {orders_added, orders_executed};
	}

	OrderDeleted handle_cancel(uint32_t order_id)
	{
		if (buy_orders.cancel(order_id))
			return {order_id, true, getCurrentTimestamp()};

		return {order_id, sell_orders.cancel(order_id), getCurrentTimestamp()};
	}
};

class ConcurrentLinkedListNodeString
{
public:
	string key;
	OrderBook *val;
	ConcurrentLinkedListNodeString *prev, *next;

	std::recursive_mutex lock;

	ConcurrentLinkedListNodeString(string key, ConcurrentLinkedListNodeString *prev, ConcurrentLinkedListNodeString *next)
		: key(key), val(new OrderBook(key)), prev(prev), next(next) {}
};

class ConcurrentLinkedListString
{
private:
	ConcurrentLinkedListNodeString *sentinel;

public:
	ConcurrentLinkedListString()
		: sentinel(new ConcurrentLinkedListNodeString("", nullptr, nullptr))
	{
		sentinel->next = sentinel;
		sentinel->prev = sentinel;
	}

	OrderBook *find(string key)
	{
		auto cur_node = sentinel;
		cur_node->lock.lock();
		cur_node->prev->lock.lock();

		while (cur_node->prev != sentinel)
		{
			if (cur_node->prev->key == key)
			{
				cur_node->prev->lock.unlock();
				cur_node->lock.unlock();
				return cur_node->prev->val;
			}

			if (cur_node->prev->prev == sentinel)
			{
				break;
			}

			cur_node = cur_node->prev;
			cur_node->prev->lock.lock();
			cur_node->next->lock.unlock();
		}

		auto *new_node = new ConcurrentLinkedListNodeString(key, cur_node->prev, cur_node);
		cur_node->prev = new_node;
		cur_node->prev->prev->next = new_node;

		cur_node->lock.unlock();
		cur_node->prev->prev->lock.unlock();

		return new_node->val;
	}
};

class OrderIdToInstrument
{
	mutex mtx;
	unordered_map<uint32_t, string> mapping;

public:
	void add(uint32_t k, string v)
	{
		std::lock_guard<std::mutex> guard(mtx);
		mapping[k] = v;
	}

	pair<bool, string> find(uint32_t k)
	{
		std::lock_guard<std::mutex> guard(mtx);
		if (mapping.count(k) == 0)
		{
			return {false, ""};
		}

		return {true, mapping[k]};
	}
};

class Exchange
{
	ConcurrentLinkedListString order_books;
	OrderIdToInstrument order_id_to_instrument;

public:
	tuple<vector<OrderAdded>, vector<OrderExecuted>, vector<OrderDeleted>> handle_order(const ClientCommand &input)
	{
		auto [type, order_id, price, count, instrument] = input;

		vector<OrderAdded> orders_added;
		vector<OrderExecuted> orders_executed;
		vector<OrderDeleted> orders_deleted;

		bool found;
		string instr;

		switch (type)
		{
		case input_cancel:
			tie(found, instr) = order_id_to_instrument.find(order_id);
			if (!found)
			{
				orders_deleted.push_back({order_id, false, getCurrentTimestamp()});
				break;
			}

			orders_deleted.push_back((*(order_books.find(instr))).handle_cancel(order_id));
			break;

		case input_buy:
			order_id_to_instrument.add(order_id, instrument);
			tie(orders_added, orders_executed) = (*(order_books.find(instrument))).handle_buy(order_id, price, count);
			break;

		case input_sell:
			order_id_to_instrument.add(order_id, instrument);
			tie(orders_added, orders_executed) = (*(order_books.find(instrument))).handle_sell(order_id, price, count);
			break;

		default:
			break;
		}

		return {orders_added, orders_executed, orders_deleted};
	}
};

void Engine::accept(ClientConnection connection)
{
	auto thread = std::thread(&Engine::connection_thread, this, std::move(connection));
	thread.detach();
}

Exchange my_exchange;

void Engine::connection_thread(ClientConnection connection)
{

	while (true)
	{
		ClientCommand input{};
		switch (connection.readInput(input))
		{
		case ReadResult::Error:
			SyncCerr{} << "Error reading input" << endl;
		case ReadResult::EndOfFile:
			return;
		case ReadResult::Success:
			break;
		}

		vector<OrderAdded> orders_added;
		vector<OrderExecuted> orders_executed;
		vector<OrderDeleted> orders_deleted;

		tie(orders_added, orders_executed, orders_deleted) = my_exchange.handle_order(input);

		for (const auto &order : orders_added)
		{
			Output::OrderAdded(order);
		}

		for (const auto &order : orders_executed)
		{
			Output::OrderExecuted(order);
		}

		for (const auto &order : orders_deleted)
		{
			Output::OrderDeleted(order);
		}
	}
}