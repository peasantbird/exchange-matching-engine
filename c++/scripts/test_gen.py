import random

NUM_CLIENTS = 50
NUM_ORDERS_PER_CLIENT = 1000
NUM_INSTRUMENTS = 1
PRICE_RANGE = 100
QTY_RANGE = 100

instruments = ["GOOG", "AAPL", "NFLX", "PLTR", "NVDA", "GME"] + [chr(65 + i) * 2 for i in range(NUM_INSTRUMENTS - 6)]
instruments = instruments[:NUM_INSTRUMENTS]

order_id = 1

print(NUM_CLIENTS)
print(".")
print("o")
for c in range(NUM_CLIENTS):
    active_orders = []
    for o in range(NUM_ORDERS_PER_CLIENT):
        if random.random() < 0.1 and active_orders:
            o = random.choice(active_orders)
            active_orders.remove(o)
            print(f"{c} C {o}")
        else:
            print(f"{c} {random.choice(['B', 'S'])} {order_id} {random.choice(instruments)} {random.randint(1, PRICE_RANGE)} {random.randint(1, QTY_RANGE)}")
            active_orders.append(order_id)
            order_id += 1

