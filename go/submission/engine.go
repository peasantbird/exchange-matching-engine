package submission

import "C"
import (
	"assign2/utils"
	"assign2/wg"
	"context"
	"fmt"
	"io"
	"net"
	"os"
	"time"
)

const VIBEZ int = 1000 // size of buffered channels

func isCorrectInsertSpot(a, b uint32, isBuyOrder bool) bool {
	if isBuyOrder {
		// For buy orders, higher prices come first
		if a > b {
			return true
		}
		if a < b {
			return false
		}
		return false
	} else {
		// For sell orders, lower prices come first
		if a < b {
			return true
		}
		if a > b {
			return false
		}
		return false
	}
}

func BuyProcessor(ctx context.Context, buyChan chan OrderAndChannel, sellChan chan OrderAndChannel, doneBuying chan struct{}) {
	restingSellOrders := []OrderAndChannel{}

	for {
		select {
		case <-ctx.Done():
			return
		case orderAndChannel, ok := <-buyChan:
			if !ok {
				return
			}

			switch orderAndChannel.Order.OrderType {
			case utils.InputBuy:
				// execute order if possible
				executions := []OrderExecuted{}
				for orderAndChannel.Order.Count > 0 && len(restingSellOrders) > 0 && restingSellOrders[0].Order.Price <= orderAndChannel.Order.Price {
					qtyExecuted := min(restingSellOrders[0].Order.Count, orderAndChannel.Order.Count)
					orderAndChannel.Order.Count -= qtyExecuted
					executions = append(executions, OrderExecuted{
						RestingId:       restingSellOrders[0].Order.OrderId,
						NewId:           orderAndChannel.Order.OrderId,
						ExecutionId:     restingSellOrders[0].ExecutionId,
						Price:           restingSellOrders[0].Order.Price,
						Count:           qtyExecuted,
						OutputTimestamp: GetCurrentTimestamp(),
					})
					restingSellOrders[0].Order.Count -= qtyExecuted
					restingSellOrders[0].ExecutionId++

					if restingSellOrders[0].Order.Count == 0 {
						restingSellOrders = restingSellOrders[1:]
					}
				}

				orderAndChannel.Channel <- Output{
					OrdersExecuted: executions,
				}

				// if not, send to SellProcessor
				if orderAndChannel.Order.Count > 0 {
					sellChan <- orderAndChannel

				} else {
					close(orderAndChannel.Channel)
				}

				<-doneBuying

			case utils.InputSell:
				// add to restingSellOrders
				insertIndex := len(restingSellOrders)
				for i, o := range restingSellOrders {
					if isCorrectInsertSpot(orderAndChannel.Order.Price, o.Order.Price, false) {
						insertIndex = i
						break
					}
				}

				restingSellOrders = append(restingSellOrders[:insertIndex], append([]OrderAndChannel{orderAndChannel}, restingSellOrders[insertIndex:]...)...)

				orderAndChannel.Channel <- Output{
					OrdersAdded: []OrderAdded{
						{
							Id:              orderAndChannel.Order.OrderId,
							Symbol:          orderAndChannel.Order.Instrument,
							Price:           orderAndChannel.Order.Price,
							Count:           orderAndChannel.Order.Count,
							IsSellSide:      true,
							OutputTimestamp: GetCurrentTimestamp(),
						},
					},
				}

				close(orderAndChannel.Channel)

			case utils.InputCancel:
				didCancel := false
				for i, o := range restingSellOrders {
					if o.Order.OrderId == orderAndChannel.Order.OrderId {
						restingSellOrders = append(restingSellOrders[:i], restingSellOrders[i+1:]...)
						didCancel = true
						break
					}
				}

				orderAndChannel.Channel <- Output{
					OrdersDeleted: []OrderDeleted{
						{
							Id:              orderAndChannel.Order.OrderId,
							CancelAccepted:  didCancel,
							OutputTimestamp: GetCurrentTimestamp(),
						},
					},
				}

				close(orderAndChannel.Channel)
				<-doneBuying
			}
		}
	}
}

func SellProcessor(ctx context.Context, sellChan chan OrderAndChannel, buyChan chan OrderAndChannel, doneSelling chan struct{}) {
	restingBuyOrders := []OrderAndChannel{}

	for {
		select {
		case <-ctx.Done():
			return
		case orderAndChannel, ok := <-sellChan:
			if !ok {
				return
			}

			switch orderAndChannel.Order.OrderType {
			case utils.InputSell:
				// execute order if possible
				executions := []OrderExecuted{}
				for orderAndChannel.Order.Count > 0 && len(restingBuyOrders) > 0 && restingBuyOrders[0].Order.Price >= orderAndChannel.Order.Price {
					qtyExecuted := min(restingBuyOrders[0].Order.Count, orderAndChannel.Order.Count)
					orderAndChannel.Order.Count -= qtyExecuted
					executions = append(executions, OrderExecuted{
						RestingId:       restingBuyOrders[0].Order.OrderId,
						NewId:           orderAndChannel.Order.OrderId,
						ExecutionId:     restingBuyOrders[0].ExecutionId,
						Price:           restingBuyOrders[0].Order.Price,
						Count:           qtyExecuted,
						OutputTimestamp: GetCurrentTimestamp(),
					})
					restingBuyOrders[0].Order.Count -= qtyExecuted
					restingBuyOrders[0].ExecutionId++

					if restingBuyOrders[0].Order.Count == 0 {
						restingBuyOrders = restingBuyOrders[1:]
					}
				}

				orderAndChannel.Channel <- Output{
					OrdersExecuted: executions,
				}

				// if not, send to BuyProcessor
				if orderAndChannel.Order.Count > 0 {
					buyChan <- orderAndChannel

				} else {
					close(orderAndChannel.Channel)
				}

				<-doneSelling

			case utils.InputBuy:
				// add to restingBuyOrders
				insertIndex := len(restingBuyOrders)
				for i, o := range restingBuyOrders {
					if isCorrectInsertSpot(orderAndChannel.Order.Price, o.Order.Price, true) {
						insertIndex = i
						break
					}
				}

				restingBuyOrders = append(restingBuyOrders[:insertIndex], append([]OrderAndChannel{orderAndChannel}, restingBuyOrders[insertIndex:]...)...)

				orderAndChannel.Channel <- Output{
					OrdersAdded: []OrderAdded{
						{
							Id:              orderAndChannel.Order.OrderId,
							Symbol:          orderAndChannel.Order.Instrument,
							Price:           orderAndChannel.Order.Price,
							Count:           orderAndChannel.Order.Count,
							IsSellSide:      false,
							OutputTimestamp: GetCurrentTimestamp(),
						},
					},
				}

				close(orderAndChannel.Channel)

			case utils.InputCancel:
				didCancel := false
				for i, o := range restingBuyOrders {
					if o.Order.OrderId == orderAndChannel.Order.OrderId {
						restingBuyOrders = append(restingBuyOrders[:i], restingBuyOrders[i+1:]...)
						didCancel = true
						break
					}
				}

				orderAndChannel.Channel <- Output{
					OrdersDeleted: []OrderDeleted{
						{
							Id:              orderAndChannel.Order.OrderId,
							CancelAccepted:  didCancel,
							OutputTimestamp: GetCurrentTimestamp(),
						},
					},
				}

				close(orderAndChannel.Channel)

				<-doneSelling

			}
		}
	}
}

// define an orderBook func that takes in a channel
func orderBook(ctx context.Context, channel chan OrderAndChannel) {
	buyChan := make(chan OrderAndChannel, VIBEZ)
	sellChan := make(chan OrderAndChannel, VIBEZ)

	currentlyExecutingBuys := make(chan struct{}, VIBEZ)
	currentlyExecutingSells := make(chan struct{}, VIBEZ)

	pendingBuy := []OrderAndChannel{}
	pendingSell := []OrderAndChannel{}

	orderIdToSide := make(map[uint32]bool)

	// Create a context that will be cancelled when the main one is
	bookCtx, cancelBook := context.WithCancel(ctx)
	defer cancelBook()

	go BuyProcessor(bookCtx, buyChan, sellChan, currentlyExecutingBuys)
	go SellProcessor(bookCtx, sellChan, buyChan, currentlyExecutingSells)

	mode := utils.InputBuy

	// Close channels when we exit
	defer func() {
		close(buyChan)
		close(sellChan)
		close(currentlyExecutingBuys)
		close(currentlyExecutingSells)
	}()

	for {
		select {
		case <-ctx.Done():
			return
		case orderAndChannel, ok := <-channel:
			if !ok {
				return
			}

			switch orderAndChannel.Order.OrderType {

			case utils.InputBuy:
				orderIdToSide[orderAndChannel.Order.OrderId] = true
				if mode == utils.InputBuy {
					currentlyExecutingBuys <- struct{}{}
					buyChan <- orderAndChannel
				} else {
					pendingBuy = append(pendingBuy, orderAndChannel)
				}
			case utils.InputSell:
				orderIdToSide[orderAndChannel.Order.OrderId] = false
				if mode == utils.InputSell {
					currentlyExecutingSells <- struct{}{}
					sellChan <- orderAndChannel
				} else {
					pendingSell = append(pendingSell, orderAndChannel)
				}
			case utils.InputCancel:
				switch orderIdToSide[orderAndChannel.Order.OrderId] {
				case false:
					if mode == utils.InputBuy {
						currentlyExecutingBuys <- struct{}{}
						buyChan <- orderAndChannel
					} else {
						pendingBuy = append(pendingBuy, orderAndChannel)
					}
				case true:
					if mode == utils.InputSell {
						currentlyExecutingSells <- struct{}{}
						sellChan <- orderAndChannel
					} else {
						pendingSell = append(pendingSell, orderAndChannel)
					}
				}
			}
		default:
			if mode == utils.InputBuy && len(currentlyExecutingBuys) == 0 {
				mode = utils.InputSell
				for _, o := range pendingSell {
					currentlyExecutingSells <- struct{}{}
					sellChan <- o
				}
				pendingSell = []OrderAndChannel{}
			} else if mode == utils.InputSell && len(currentlyExecutingSells) == 0 {
				mode = utils.InputBuy
				for _, o := range pendingBuy {
					currentlyExecutingBuys <- struct{}{}
					buyChan <- o
				}
				pendingBuy = []OrderAndChannel{}
			}
		}
	}
}

type Engine struct {
	wg                    *wg.WaitGroup
	sequencerChannel      chan OrderAndChannel
	instrumentToOrderBook map[string]chan OrderAndChannel
	orderIdToInstrument   map[uint32]string
	ctx                   context.Context
	cancelFunc            context.CancelFunc
}

func (e *Engine) Init(ctx context.Context, wg *wg.WaitGroup) {
	e.wg = wg
	e.ctx, e.cancelFunc = context.WithCancel(ctx)
	e.sequencerChannel = make(chan OrderAndChannel, VIBEZ)
	e.instrumentToOrderBook = make(map[string]chan OrderAndChannel)
	e.orderIdToInstrument = make(map[uint32]string)

	// Start the sequencer
	e.wg.Add(1)
	go func() {
		defer e.wg.Done()
		e.sequencer()
	}()
}

func (e *Engine) sequencer() {
	// Close all instrument channels when we're done
	defer func() {
		for _, ch := range e.instrumentToOrderBook {
			close(ch)
		}
	}()

	for {
		select {
		case <-e.ctx.Done():
			return
		case orderAndChannel, ok := <-e.sequencerChannel:
			if !ok {
				return
			}

			switch orderAndChannel.Order.OrderType {
			case utils.InputCancel:
				instrument, exists := e.orderIdToInstrument[orderAndChannel.Order.OrderId]
				if exists {
					e.instrumentToOrderBook[instrument] <- orderAndChannel
				} else {
					// Order not found, send response directly
					orderAndChannel.Channel <- Output{
						OrdersDeleted: []OrderDeleted{
							{
								Id:              orderAndChannel.Order.OrderId,
								CancelAccepted:  false,
								OutputTimestamp: GetCurrentTimestamp(),
							},
						},
					}
					close(orderAndChannel.Channel)
				}
			default:
				instrument := orderAndChannel.Order.Instrument

				e.orderIdToInstrument[orderAndChannel.Order.OrderId] = instrument
				if _, ok := e.instrumentToOrderBook[instrument]; !ok {
					e.instrumentToOrderBook[instrument] = make(chan OrderAndChannel, VIBEZ)
					e.wg.Add(1)
					go func(ctx context.Context, ch chan OrderAndChannel) {
						defer e.wg.Done()
						orderBook(ctx, ch)
					}(e.ctx, e.instrumentToOrderBook[instrument])
				}
				e.instrumentToOrderBook[instrument] <- orderAndChannel
			}
		}
	}
}

func (e *Engine) Shutdown(ctx context.Context) {
	// Cancel our context to signal shutdown to all goroutines
	if e.cancelFunc != nil {
		e.cancelFunc()
	}

	// Close the sequencer channel to stop processing new orders
	close(e.sequencerChannel)

	// Wait for all goroutines to finish
	e.wg.Wait()
}

func (e *Engine) Accept(ctx context.Context, conn net.Conn) {
	e.wg.Add(2)

	// Create context for this connection that will be cancelled when either the engine shuts down
	// or the parent context is cancelled
	connCtx, cancelConn := context.WithCancel(e.ctx)

	go func() {
		defer e.wg.Done()
		defer cancelConn()

		select {
		case <-connCtx.Done():
		case <-ctx.Done():
		}

		conn.Close()
	}()

	// This goroutine handles the connection.
	go func() {
		defer e.wg.Done()
		defer cancelConn()
		handleConn(connCtx, conn, e)
	}()
}

func handleConn(ctx context.Context, conn net.Conn, e *Engine) {
	defer conn.Close()

	for {
		select {
		case <-ctx.Done():
			return
		default:
			// Check if there's input to read, with timeout to allow context cancellation
			err := conn.SetReadDeadline(time.Now().Add(50 * time.Millisecond))
			if err != nil {
				return
			}

			in, err := utils.ReadInput(conn)
			if err != nil {
				if err != io.EOF && !os.IsTimeout(err) {
					_, _ = fmt.Fprintf(os.Stderr, "Error reading input: %v\n", err)
				}
				if err == io.EOF {
					return
				}
				// If it's a timeout, just continue and check context again
				continue
			}

			outputChannel := make(chan Output, 1)
			orderAndChannel := OrderAndChannel{
				Order:   in,
				Channel: outputChannel,
			}

			e.sequencerChannel <- orderAndChannel

			processOutput := true
			for processOutput {

				output, ok := <-outputChannel
				if !ok {
					processOutput = false
					break
				}

				for _, orderAdded := range output.OrdersAdded {
					utils.OutputOrderAdded(utils.Input{
						OrderId:    orderAdded.Id,
						Instrument: orderAdded.Symbol,
						Price:      orderAdded.Price,
						Count:      orderAdded.Count,
						OrderType: func() utils.InputType {
							if orderAdded.IsSellSide {
								return utils.InputSell
							}
							return utils.InputBuy
						}(),
					}, orderAdded.OutputTimestamp)
				}
				for _, orderExecuted := range output.OrdersExecuted {
					utils.OutputOrderExecuted(
						orderExecuted.RestingId,
						orderExecuted.NewId,
						orderExecuted.ExecutionId+1,
						orderExecuted.Price,
						orderExecuted.Count,
						orderExecuted.OutputTimestamp,
					)
				}
				for _, orderDeleted := range output.OrdersDeleted {
					utils.OutputOrderDeleted(utils.Input{
						OrderId: orderDeleted.Id,
					}, orderDeleted.CancelAccepted, orderDeleted.OutputTimestamp)
				}

			}
		}
	}
}

func GetCurrentTimestamp() int64 {
	return time.Now().UnixNano()
}

// OrderAdded contains information about a new order being added
type OrderAdded struct {
	Id              uint32
	Symbol          string
	Price           uint32
	Count           uint32
	IsSellSide      bool
	OutputTimestamp int64
}

// OrderExecuted contains information about an order being executed
type OrderExecuted struct {
	RestingId       uint32
	NewId           uint32
	ExecutionId     uint32
	Price           uint32
	Count           uint32
	OutputTimestamp int64
}

// OrderDeleted contains information about an order being deleted
type OrderDeleted struct {
	Id              uint32
	CancelAccepted  bool
	OutputTimestamp int64
}

// Replace the incomplete Output struct
type Output struct {
	OrdersAdded    []OrderAdded    // Dynamic list of added orders
	OrdersExecuted []OrderExecuted // Dynamic list of executed orders
	OrdersDeleted  []OrderDeleted  // Dynamic list of deleted orders
}

type OrderAndChannel struct {
	Order       utils.Input
	ExecutionId uint32
	Channel     chan Output
}
