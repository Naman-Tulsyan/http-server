Day 1-2: raw socket → accept one client → parse a basic GET request → return a static response. This alone teaches you the request lifecycle.
Day 3-4: multi-client handling — start with fork() or one-thread-per-connection so you understand why it doesn't scale, then move to epoll
Day 5-6: thread pool + keep-alive + basic routing (serve different paths/files)
Day 7: chunked transfer encoding + simple logging
Day 8: benchmark with wrk, compare against nginx, write down numbers
Day 9: buffer/cleanup, README, push to GitHub



### What you're building, in one sentence
- A multi-client HTTP/1.1 server in C, built directly on raw sockets — no frameworks — that can serve real web pages, handle thousands of concurrent connections efficiently, and has benchmark numbers to prove it.

### The complete feature list (what "done" looks like)
By the end, your server will:

- Accept and respond to real HTTP requests from a browser/curl
- Handle multiple clients simultaneously (not one-at-a-time) using epoll
- Properly parse HTTP requests — method, path, headers, body
- Route different paths to different responses (serve actual files from disk)
- Support persistent connections (keep-alive) instead of closing after every request
- Use a thread pool so CPU-heavy work doesn't block other clients
- Have benchmark numbers (requests/sec, latency under load) comparing it to nginx

### That feature list is your resume bullet points later — each one becomes a line.

- Day 1 (today)socket() → bind() → listen() → accept() → read request → send hardcoded HTML backThe 4-function lifecycle, file descriptors, blocking calls
- Day 2Parse the request line (GET /path HTTP/1.1) — extract method + path with sscanf/string functions. Serve different text for / vs /aboutString parsing in C, basic routing
- Day 3Serve actual files from disk (fopen/fread) instead of hardcoded strings. Add proper Content-Type based on file extensionFile I/O, MIME types
- Day 4Hit the wall: try connecting 2 browser tabs at once, watch the 2nd one hang. Learn why. Rewrite using epoll_create, epoll_ctl, epoll_waitEvent-driven I/O, the actual mechanism behind Node's event loop
- Day 5Finish epoll version — handle multiple clients concurrently, non-blocking socketsNon-blocking I/O, edge cases (partial reads/writes)
- Day 6Add a thread pool: worker threads pick up parsed requests so one slow client can't block othersThreads, mutexes, producer-consumer queue
- Day 7Keep-alive support — don't close connection after one request; handle multiple requests per connectionHTTP/1.1 connection semantics, Connection header
- Day 8Benchmark: install wrk, run load tests against your server and against nginx, record numbers (req/sec, p99 latency)Performance measurement, what "fast" actually means
- Day 9Polish: error handling (404s, malformed requests), clean up code, write README with architecture diagram + benchmark table, push to GitHubDocumentation, the resume-facing artifact


## Q. What is C10k problem?
ans - The C10k problem is the challenge of handling 10,000 concurrent client connections on a server efficiently.

The term comes from “C10k” = “concurrent 10 thousand.” The core issue is not raw throughput, but managing many open sockets at once without wasting CPU or memory on one-thread-per-connection designs. Older server models often used a separate thread or process per client, which breaks down at that scale.

Common solutions include event-driven I/O and multiplexing mechanisms such as select, poll, epoll on Linux, or kqueue on BSD/macOS. Modern servers often combine non-blocking sockets with an event loop, so one thread can supervise thousands of idle or lightly active connections.



docker build -t http-server-dev . 
// use build only when you change something in Dockerfile


to start the container

```
docker run -it \
--name http-server \
-v "$(pwd)":/app \
-w /app \
-p 8080:8080 \
http-server-dev
```

to start docker container
docker start -ai http-server-dev-container

to run inside docker
gcc -Wall -Wextra -Wpedantic -g \
-o server server.c -pthread

./server



## Level Triggered
we are using EPOLLIN which is level triggered, means linux will keep reminding if the file_descriptor has something to read. let server_fd has 3 client A B C. epoll_wait will keep reminding until all 3 gets accepted.

## Edege Triggering
level triggering keep notifying if fd has something to read, but edge trigger notify only when state change from empty to non-empty. so if kernal's recieving buffer has 10 bytes. you read 4 bytes, it has still 6 bytes to read. level triggering will keep notifying untill you read complete 10 bytes. but edge triggering will not notify you again, as it's state is not changing, it was non-empty and now also it is non-empty

## Does one read() always return one http request ? (Partial Read Case)
- not necessarily, TCP connection read byte stream of packets send over network. read return the number of byte currently available in socket, so it may require multiple read to get one complete http request. And it may also be case that one read can have multiple http request if connection is persistant.
- Similary partial write works, you run write(), it write the response in linux send buffer, if send buffer is full, you can't write response, so you have to do multiple write. in this case write returns -1 with errorno = EAGAIN

