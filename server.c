#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <unistd.h>
#include <netdb.h>
#include <stdint.h>
#include <errno.h>
#include <pthread.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <fcntl.h>

// DEFINITIONS ////////////////////////
#define USAGE_ERROR_MSG "Usage: ./uqfacedetect clientlimit maxsize [port]\n"
#define PORT_ERROR_MSG "uqfacedetect: unable to listen on given port \"%s\"\n"
#define IMG_TOO_LARGE "image too large"
#define IMG_0_BYTES "image is 0 bytes"
#define INVALID_OP "invalid operation type"
#define INVALID_PROTOCOL "invalid message"
#define PROTOCOL_PREFIX 0x23107231
#define MAX_IMAGE_SIZE

#define OP_OUTPUT 2
#define OP_ERROR 3
#define NUM_PREFIX_BYTES 4
#define FOUR_BYTE 4
#define LISTEN_NUM 10
#define MIN_ARGS 3
#define MAX_ARGS 4
#define INPUT_BUFFER 4096
#define MAX_CLIENT 10000

// ENUM/STRUCTS ///////////////////////

// define exit statuses
typedef enum {
    EXIT_OK_STATUS = 0,
    EXIT_USAGE_STATUS = 8,
    EXIT_PORT_STATUS = 7
} ExitStatus;

// holds raw parameters
typedef struct {
    int clientLimit; // must be between 0 - 10000
    uint32_t maxSize; // less then or equal to 2^32
    char* port;
} RawParams;

// holds header args (not incl prefix)
typedef struct {
    uint8_t operation;
    uint32_t size;
} HeaderArgs;

// holds the args to be passed to thread
typedef struct {
    int fd;
    uint32_t maxSize;
} ThreadArgs;

// holds images
typedef struct {
    uint32_t size;
    uint8_t* image;
    uint32_t replaceSize;
    uint8_t* replaceImg;
} Images;

// ERROR FUNCTIONS ////////////////////

/* called when there is a commandline error
 * exits with respective code and message*/
void usage_error()
{
    fprintf(stderr, USAGE_ERROR_MSG);
    exit(EXIT_USAGE_STATUS);
}

/* called when some error occurs opening/connecting etc to port
 * exits with respective code and message*/
void port_error(const char* port)
{
    fprintf(stderr, PORT_ERROR_MSG, port);
    exit(EXIT_PORT_STATUS);
}

// PARSING ////////////////////////////

// parses the client limit
int get_clientlimit(const char* arg)
{
    // if empty string error
    if (arg[0] == '\0') {
        usage_error();
    }
    errno = 0;
    char* endptr;
    long val = strtol(arg, &endptr, LISTEN_NUM);

    if (errno == ERANGE || val < 0 || val > MAX_CLIENT || *endptr != '\0') {
        usage_error();
    }
    return (int)val;
}

// parses the maxsize
uint32_t get_maxsize(const char* arg)
{
    // if empty string error
    if (arg[0] == '\0') {
        usage_error();
    }
    errno = 0;
    char* endptr;
    unsigned long val = strtoul(arg, &endptr, LISTEN_NUM);
    // error check
    if (errno == ERANGE || val > UINT32_MAX || *endptr != '\0') {
        usage_error();
    }
    return (uint32_t)val;
}

// use get_clientlimit and get_maxsize to parse commandline then get port
RawParams parse_commandline(int argc, char* argv[])
{
    // init struct
    RawParams params = {0};
    // initial error checking
    if (argc < MIN_ARGS || argc > MAX_ARGS) {
        usage_error();
    }
    argc--, argv++; // skip program name
    // get and check first arg (clientlimit)
    params.clientLimit = get_clientlimit(argv[0]);
    // get and check second arg (maxsize)
    params.maxSize = get_maxsize(argv[1]);
    if (argc > 2 && argv[2][0] == '\0') {
        usage_error();
    } else if (argc) {
        params.port = argv[2];
    }
    return params;
}

// SERVER /////////////////////////////

/* opens the server to listen for connections */
int open_listen(const char* port)
{
    if (!(port)) {
        port = "0";
    }
    struct addrinfo* ai = 0;
    struct addrinfo hints;

    memset(&hints, 0, sizeof(struct addrinfo));
    hints.ai_family = AF_INET; // IPv4
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE; // listen on all IP addresses

    int err;
    if ((err = getaddrinfo(NULL, port, &hints, &ai))) {
        freeaddrinfo(ai);
        port_error(port);
    }
    // create socket
    int listenfd = socket(AF_INET, SOCK_STREAM, 0); // 0=default proto TCP
    if (listenfd < 0) {
        port_error(port);
    }
    // Allow address (port number) to be reused immediately
    int optVal = 1;
    if (setsockopt(listenfd, SOL_SOCKET, SO_REUSEADDR, &optVal, sizeof(int))
            < 0) {
        port_error(port);
    }
    // bind socket to address
    if (bind(listenfd, ai->ai_addr, sizeof(struct sockaddr)) < 0) {
        port_error(port);
    }
    // indicate willingness to listen on socket
    if (listen(listenfd, LISTEN_NUM) < 0) {
        port_error(port);
    }
    struct sockaddr_in sin;
    socklen_t len = sizeof(sin);
    if (getsockname(listenfd, (struct sockaddr*)&sin, &len) == -1) {
        port_error(port);
    }
    fprintf(stderr, "%d\n", ntohs(sin.sin_port));
    fflush(stderr);

    return listenfd;
}

// if prefix is bad, load the bad prefix file and send it
void bad_prefix_response(int fd)
{
    const char* path = "/local/courses/csse2310/resources/a4/responsefile";
    char buffer[INPUT_BUFFER];
    ssize_t bytes;

    int fileFd = open(path, O_RDONLY);
    if (fileFd < 0) {
        close(fd);
        return;
    }
    // send file contents
    while ((bytes = read(fileFd, buffer, sizeof(buffer))) > 0) {
        ssize_t sent = 0;
        while (sent < bytes) {
            ssize_t n = write(fd, buffer + sent, bytes - sent);
            if (n <= 0) {
                break; // conn closed
            }
            sent += n;
        }
    }
    close(fileFd);
    close(fd);
}

// reads an exact number of bytes from fd
int read_exact(int fd, void* buf, size_t len)
{
    size_t total = 0;
    uint8_t* ptr = buf;

    while (total < len) {
        ssize_t n = read(fd, ptr + total, len - total);
        if (n <= 0) {
            return -1;
        }
        total += n;
    }
    return 0;
}

// send an error response to client
void send_error_response(int fd, const char* msg, uint8_t opCode)
{
    // init vars
    uint32_t prefix = PROTOCOL_PREFIX;
    uint32_t length = strlen(msg);
    uint32_t netLen = length;

    // send protocol header args
    if (write(fd, &prefix, FOUR_BYTE) != FOUR_BYTE) {
        perror("write prefix");
        return;
    }
    if (write(fd, &opCode, 1) != 1) {
        perror("write op code");
        return;
    }
    if (write(fd, &netLen, FOUR_BYTE) != FOUR_BYTE) {
        perror("write size");
        return;
    }
    // send error message itself
    ssize_t sent = 0;
    while (sent < (ssize_t)length) {
        ssize_t n = write(fd, msg + sent, length - sent);
        if (n <= 0) {
            perror("write error msg");
            return;
        }
        sent += n;
    }
}

// helper function to parse message from client
int parse_msg_header(
        int fd, uint32_t maxsize, uint8_t* operation, uint32_t* size)
{
    // read the operation
    if (read_exact(fd, operation, 1) < 0) {
        send_error_response(fd, INVALID_PROTOCOL, OP_ERROR);
        close(fd);
        return 1;
    }
    if (*operation != 0 && *operation != 1) {
        send_error_response(fd, INVALID_OP, OP_ERROR);
        close(fd);
        return 1;
    }
    // read size
    if (read_exact(fd, size, FOUR_BYTE) < 0) {
        send_error_response(fd, INVALID_PROTOCOL, OP_ERROR);
        close(fd);
        return 1;
    }
    // error check
    if (*size > maxsize) {
        send_error_response(fd, IMG_TOO_LARGE, OP_ERROR);
        close(fd);
        return 1;
    }
    if (*size == 0) {
        send_error_response(fd, IMG_0_BYTES, OP_ERROR);
        close(fd);
        return 1;
    }
    return 0;
}

// helper function to get the image(s) from client msg
int get_img_data(int fd, uint8_t* image, uint32_t size)
{
    // get img data
    if (read_exact(fd, image, size) < 0) {
        send_error_response(fd, INVALID_PROTOCOL, OP_ERROR);
        close(fd);
        return 1;
    }
    return 0;
}

// function which is called by threads
void* client_thread(void* arg)
{
    // dereference the struct
    ThreadArgs args = *(ThreadArgs*)arg;
    free(arg);
    // init vars
    int fd = args.fd;
    uint32_t maxsize = args.maxSize;
    uint32_t prefix = 0;

    // read prefix
    if (read_exact(fd, &prefix, FOUR_BYTE) < 0) {
        close(fd);
        return NULL;
    }
    // if prefix is bad - send auto response
    if (prefix != PROTOCOL_PREFIX) {
        bad_prefix_response(fd);
        return NULL;
    }
    // read operation and size
    uint8_t operation = 0;
    uint32_t size = 0;
    // parse header
    if (parse_msg_header(fd, maxsize, &operation, &size)) {
        return NULL;
    }
    // handle images
    uint8_t* image = malloc(size);
    if (get_img_data(fd, image, size)) {
        return NULL;
    }
    return NULL; // could have called pthread_exit(NULL)
}

/* processes new connections to the server */
void process_connections(int fdserver, int conlim, uint32_t maxsize)
{
    int fd;
    struct sockaddr_in fromAddr;
    socklen_t fromAddrSize;
    int numConnections = 0;
    // repeatedly accept connections and process data
    while (1) {
        fromAddrSize = sizeof(struct sockaddr_in);
        // block waiting for new connnection
        fd = accept(fdserver, (struct sockaddr*)&fromAddr, &fromAddrSize);
        if (fd < 0) {
            perror("error accepting connection");
            exit(1);
        }

        // turn client address into hostname
        char hostname[NI_MAXHOST];
        int error = getnameinfo((struct sockaddr*)&fromAddr, fromAddrSize,
                hostname, NI_MAXHOST, NULL, 0, 0);
        if (error) {
            fprintf(stderr, "Error getting hostname: %s\n",
                    gai_strerror(error));
        }
        // create a thread to deal with client

        // create struct to pass
        ThreadArgs* args = malloc(sizeof(ThreadArgs));
        args->fd = fd;
        args->maxSize = maxsize;
        pthread_t threadID;
        // if less then limit, create new thread for connection
        if (numConnections < conlim || conlim == 0) {
            pthread_create(&threadID, NULL, client_thread, args);
            pthread_detach(threadID);
        }
    }
}

// MAIN ///////////////////////////////

int main(int argc, char* argv[])
{
    // parse commandline
    RawParams params = parse_commandline(argc, argv);
    // open the server to get connections
    int fdServer = open_listen(params.port);
    // handle any connections
    process_connections(fdServer, params.clientLimit, params.maxSize);
    return 0;
}
