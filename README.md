# High Performance HTTP Server in C

An event-driven HTTP server built completely from scratch in C to understand how real web servers work under the hood. The project focuses on Linux networking, non-blocking sockets, `epoll`, thread pools, synchronization primitives, and HTTP protocol internals instead of relying on existing web frameworks.

---

## Features

* Event-driven architecture using **epoll**
* Edge-triggered event notifications (`EPOLLET`)
* Non-blocking sockets
* Thread pool using POSIX threads
* Producer-Consumer task queue
* Mutexes and Condition Variables for synchronization
* Static file serving
* HTTP request parsing
* HTTP response generation
* HTTP Keep-Alive support
* Partial Read handling
* Partial Write handling
* Client state machine
* MIME type detection
* Docker support
* Makefile based build system

---

## Architecture

```
                         Client
                            │
                            ▼
                    Listening Socket
                            │
                            ▼
                       epoll_wait()
                            │
          ┌─────────────────┴─────────────────┐
          │                                   │
          ▼                                   ▼
   New Client Connection             Existing Client Event
          │                                   │
      accept()                          Read Request
          │                                   │
          ▼                                   ▼
  Register with epoll                Push Task to Queue
                                              │
                                              ▼
                                    Worker Thread Pool
                                              │
                                    Parse HTTP Request
                                              │
                                    Build HTTP Response
                                              │
                                              ▼
                                      Enable EPOLLOUT
                                              │
                                              ▼
                                     Send HTTP Response
                                              │
                            ┌─────────────────┴────────────────┐
                            ▼                                  ▼
                    Reset Client (Keep-Alive)          Close Connection
```

---

## Client Lifecycle

Each client connection is represented by a dedicated client object.

```
READING
    │
    ▼
BUILDING_RESPONSE
    │
    ▼
WRITING
    │
    ├──────────────► READING (Keep Alive)
    │
    ▼
CLOSING
```

The server never blocks while waiting for I/O. Instead, every client progresses through different states based on events received from `epoll`.

---

## Technologies & Concepts Used

### Networking

* TCP Socket Programming
* `socket()`
* `bind()`
* `listen()`
* `accept()`
* Non-blocking sockets

### Event Driven I/O

* `epoll_create1()`
* `epoll_ctl()`
* `epoll_wait()`
* Edge Triggered (`EPOLLET`)
* `EPOLLIN`
* `EPOLLOUT`

### Multithreading

* POSIX Threads
* Thread Pool
* Producer Consumer Queue
* Mutex
* Condition Variable

### HTTP

* HTTP Request Parsing
* HTTP Header Parsing
* Static File Serving
* Content-Type Detection
* HTTP Keep-Alive
* Persistent Connections

### Systems Programming

* Partial Reads
* Partial Writes
* Event Loop
* Client State Machine
* Memory Management
* File Descriptors
* Synchronization

---

## Request Lifecycle

Every incoming request follows the following pipeline:

```
Client

    │

    ▼

TCP Connection

    │

    ▼

epoll_wait()

    │

    ▼

accept()

    │

    ▼

Register Client with epoll

    │

    ▼

Read HTTP Request

    │

    ▼

Push Task into Queue

    │

    ▼

Worker Thread

    │

    ▼

Parse HTTP Request

    │

    ▼

Build HTTP Response

    │

    ▼

Enable EPOLLOUT

    │

    ▼

Write Response

    │

    ▼

Keep Alive ? ───── Yes ───► Reset Client

         │

         No

         ▼

Close Connection
```

---

## Performance Benchmark

The server was benchmarked using ApacheBench (`ab`).

### Test Configuration

* Total Requests: **50,000**
* Concurrency Level: **500**
* Failed Requests: **0**

### Benchmark Results

| Metric             | Result  |
| ------------------ | ------- |
| Total Requests     | 50,000  |
| Concurrent Clients | 500     |
| Failed Requests    | 0       |
| Requests / Second  | ~3,090  |
| Average Latency    | ~162 ms |
| Maximum Latency    | 225 ms  |

These benchmarks were executed against the Dockerized server running on localhost.

---

## Project Structure

```
.
├── src
│   ├── main.c
│   ├── client.c
│   ├── client.h
│   ├── http.c
│   ├── http.h
│   ├── queue.c
│   ├── queue.h
│   ├── worker.c
│   ├── worker.h
│   ├── epoll_utils.c
│   ├── epoll_utils.h
│   ├── utils.c
│   └── utils.h
│
├── www
│   ├── index.html
│   ├── style.css
│   └── ...
│
├── Dockerfile
├── Makefile
└── README.md
```

---

## Build

Clone the repository

```bash
git clone https://github.com/Naman-Tulsyan/http-server.git
cd http-server
```

Compile

```bash
make
```

Run

```bash
make run
```

The server starts on

```
http://localhost:8080
```

---

## Docker

Build

```bash
docker build -t http-server-dev .
```

Run

```bash
docker run -it \
--name http-server \
-v "$(pwd)":/app \
-w /app \
-p 8080:8080 \
http-server-dev
```

---

## Testing

Using curl

```bash
curl http://localhost:8080/
```

Benchmark using ApacheBench

```bash
ab -n 10000 -c 100 http://localhost:8080/
```

---

## Future Improvements

Some production-grade features intentionally left out to keep the project focused on learning systems programming:

* Zero-copy file transfer using `sendfile()`
* HTTP POST support
* Chunked Transfer Encoding
* File caching
* Dynamic routing
* HTTPS (TLS)
* HTTP/2
* Compression (gzip / brotli)
* Logging framework
* Configuration file support

---

## What I Learned

This project helped me gain a much deeper understanding of how high-performance servers work internally.

Some of the key concepts explored include:

* Linux socket programming
* Event-driven architecture
* Edge-triggered `epoll`
* Non-blocking I/O
* Thread pool design
* Synchronization using mutexes and condition variables
* Producer-Consumer pattern
* HTTP protocol internals
* Client state management
* Partial reads and writes
* Benchmarking concurrent servers

---

## License

This project is intended for educational purposes and to explore systems programming concepts from first principles.
