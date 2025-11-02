#ifndef ORDER_STRUCTS_HPP
#define ORDER_STRUCTS_HPP

#include <cstdint>

struct OrderAdded
{
    uint32_t id;
    const char *symbol;
    uint32_t price;
    uint32_t count;
    bool is_sell_side;
    intmax_t output_timestamp;
};

struct OrderExecuted
{
    uint32_t resting_id;
    uint32_t new_id;
    uint32_t execution_id;
    uint32_t price;
    uint32_t count;
    intmax_t output_timestamp;
};

struct OrderDeleted
{
    uint32_t id;
    bool cancel_accepted;
    intmax_t output_timestamp;
};

#endif // ORDER_STRUCTS_HPP