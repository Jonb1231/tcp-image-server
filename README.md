# TCP Image Server

A C-based client/server project that sends image-processing requests over TCP using a custom binary protocol.

## Overview
This project was originally built as a university systems programming assignment and cleaned up for portfolio use. It demonstrates:

- TCP socket programming in C
- multi-client server handling with `pthread`
- binary protocol parsing and validation
- file and image payload transfer over the network
- error handling for invalid protocol messages

## Project Structure

```text
src/client.c   # client implementation
src/server.c   # server implementation
Makefile       # build commands
```

## Features

### Client
- Connects to a server on a specified port
- Builds protocol messages for image detection / replacement requests
- Sends image payloads to the server
- Receives either processed output or protocol / application errors
- Supports command-line flags for alternate input/output file paths

### Server
- Opens a TCP listening socket
- Accepts multiple client connections
- Parses and validates message headers and payload sizes
- Responds with protocol-compliant error messages where appropriate
- Uses threads to handle client connections concurrently

## Build

```bash
make
```

This produces:

- `uqfaceclient`
- `uqfacedetect`

## Notes
- This repository is intended to show systems programming and protocol design work.
- Some environment-specific assignment dependencies may still apply depending on where it is built.
- The original Subversion export and assignment artefacts were removed so the repository is cleaner and easier to review.

## Tech Stack
- C
- POSIX sockets
- pthreads
- Make / GCC
- Linux
