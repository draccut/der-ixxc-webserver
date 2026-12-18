# der-ixxc-webserver

## Quickstart

Build and run the example frontend in 4 steps:

```bash
nix-shell
make example       # generate the frontend archive
make all           # compile the server
bin/ixxc_server    # start serving the frontend
make test          # run tests in other shell
```

**Requirements:** a C compiler (e.g., `gcc`) and `make`.
The server will listen on its default port and serve the bundled frontend directly from memory at `127.0.0.1:8080`

## How the ixxc-web-server works

For heavyweight CMS platforms, such as PHP-based systems, the generated front-end files are often crawled and then served by a lightweight 
web server running in a Docker container. This approach results in significantly more lightweight virtualization, as the separate file system 
depends only on the page logic. 

### Linux Processes and User

The server starts with a parent root process. This initialization process creates a logger process 
as well as several worker processes. The parent process handles the initial setup, such as creating the log file and establishing permissions. 
Subsequently, it drops its root privileges and processes interrupts or signals in order to send commands to the child processes.

The worker processes communicate with web browsers. Having multiple workers allows the server to handle several requests 
at the same time, making use of multiple CPU cores. Because of this, the data often stays in the shared L3 cache, which makes responses very fast. 
Workers are not restarted automatically if they crash, to avoid undefined behavior. 
Multiple workers are there to keep response times short. The server runs under a user account with no login shell. 

### Memory Management

Frontend code, images, and documents are stored in the `rodata` segment and accessed through an offset table, which is created at compile time. 
All the data is kept in one large vector, similar to a custom file system. When the main thread starts, it calculates and allocates 
the required memory. This memory area does not change during runtime. All other dynamic memory is small and only exists on the stack. 

The workers and the logger share a memory area of 255 pages, which acts as a ring buffer. 
Workers write log messages to the next free slot, and the logger reads them and writes them to disk.
This method is fast and does not block the workers with I/O operations. Another purpose of this architecture 
is to strictly separate file access from network access. 

### Constant-time verification of file paths for hiding endpoints

Every request is copied into a fixed-size buffer, with a maximum size of one page (**0x1000** bytes).
Before that, the page is overwritten once more with 0x0. Both empty URLs and URLs that are too long (**0x1000** bytes or more) 
are padded or cut to the same length. The server compares this fixed-size buffer against every allowed endpoint using XOR operations over the whole page. 

