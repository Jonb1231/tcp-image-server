#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <unistd.h>
#include <netdb.h>

// DEFINITIONS //////////////////////////////

#define USAGE_ERROR_MSG                                                        \
    "Usage: ./uqfaceclient port [--replaceimage filename] "                    \
    "[--output filename] [--detectfilename filename]\n"
#define INPUT_FILE_MSG                                                         \
    "uqfaceclient: unable to open the input file \"%s\" "                      \
    "for reading\n"
#define OUTPUT_FILE_MSG                                                        \
    "uqfaceclient: cannot open the output file \"%s\" "                        \
    "for writing\n"
#define CONNECTION_ERROR_MSG                                                   \
    "uqfaceclient: unable to connect to the server on port \"%s\"\n"
#define RECEIVE_ERROR_MSG                                                      \
    "uqfaceclient: got the following error message: \"%.*s\"\n"
#define UNKNOWN_RECEIVE_ERROR_MSG                                              \
    "uqfaceclient: unexpected communication error\n"

#define IMAGE_CAPACITY 8192

#define PROTOCOL_PREFIX 0x23107231
#define OP_DETECT 0
#define OP_REPLACE 1
#define OP_OUTPUT 2
#define OP_ERROR 3
#define NUM_PREFIX_BYTES FOUR_BYTES
#define FOUR_BYTES 4
#define HEADER_SIZE 9
#define OPERATION_BYTE_NUM 5

// ENUM/STRUCTS /////////////////////////////

// error codes
typedef enum {
    EXIT_OK_STATUS = 0,
    EXIT_USAGE_STATUS = 10,
    EXIT_INPUT_FILE = 3,
    EXIT_OUTPUT_FILE = 17,
    EXIT_PORT_STATUS = 7,
    EXIT_RECEIVED_STATUS = 5,
    EXIT_UNKNOWN_RECEIVED = 15
} ExitStatus;

// Struct for command line info
typedef struct {
    char* port;
    char* replaceImg;
    char* output;
    char* detectFilename;
} RawParams;

// holds connection FDs
typedef struct {
    int send;
    int receive;
} Connection;

// Holds image data
typedef struct {
    uint8_t* detectData;
    size_t detectSize;
    uint8_t* replaceData;
    size_t replaceSize;
} InputImages;

// holds server response data
typedef struct {
    uint8_t operation;
    uint32_t size;
    uint8_t* payload;
} ServerResponse;

// ERROR FUNCTIONS /////////////////////////

/* For all error functions:
 * if called will print respective message and exit with respective code */

void receive_error(const char* message, size_t size)
{
    fprintf(stderr, RECEIVE_ERROR_MSG, (int)size, message);
    exit(EXIT_RECEIVED_STATUS);
}

void unknown_receive_error()
{
    fprintf(stderr, UNKNOWN_RECEIVE_ERROR_MSG);
    exit(EXIT_UNKNOWN_RECEIVED);
}

void usage_error()
{
    fprintf(stderr, USAGE_ERROR_MSG);
    exit(EXIT_USAGE_STATUS);
}

void input_file_error(char* filename)
{
    fprintf(stderr, INPUT_FILE_MSG, filename);
    exit(EXIT_INPUT_FILE);
}

void output_file_error(char* filename)
{
    fprintf(stderr, OUTPUT_FILE_MSG, filename);
    exit(EXIT_OUTPUT_FILE);
}

void connection_error(const char* port)
{
    fprintf(stderr, CONNECTION_ERROR_MSG, port);
    exit(EXIT_PORT_STATUS);
}

// COMMAND LINE PARSING ////////////////////

/* Parses the command line - does not check the parsed values for validity */
RawParams parse_commandline(int argc, char* argv[])
{
    // flags
    bool replaceimg = false;
    bool output = false;
    bool detectFilename = false;
    // check command line is not empty
    if (argv[1] && argv[1][0] == '\0' && !isatty(fileno(stdin))) {
        usage_error();
    } else if ((argc < 2 || argv[1][0] == '\0') && isatty(fileno(stdin))) {
        usage_error();
    }
    RawParams params = {0}; // init to empty / no arrays etc so no malloc
    argc--, argv++; // skip program name
    // first get port
    if (argv[0] && *argv[0]) {
        params.port = argv[0];
    } else {
        usage_error();
    }
    argc--, argv++;
    // now get other optional params
    if (argv[0] && (!(*argv[0]) || strncmp(argv[0], "--", 2) != 0)) {
        usage_error();
    }
    while (argv[0] && strncmp(argv[0], "--", 2) == 0) {
        if (strcmp(argv[0], "--replaceimage") == 0 && argv[1] && *argv[1]
                && !replaceimg) {
            params.replaceImg = argv[1];
            replaceimg = true;
        } else if (strcmp(argv[0], "--output") == 0 && argv[1] && *argv[1]
                && !output) {
            params.output = argv[1];
            output = true;
        } else if (strcmp(argv[0], "--detectfilename") == 0 && argv[1]
                && *argv[1] && !detectFilename) {
            params.detectFilename = argv[1];
            detectFilename = true;
        } else {
            usage_error();
        }
        // adjust pointers (default)
        argc -= 2;
        argv += 2;
    }
    if (argc != 0) {
        usage_error();
    }
    return params;
}

/* checks that any given file paths exist, then converts them and returns
 * Params struct*/
void check_param_files(RawParams rawParams)
{
    // check files can be opened
    if (rawParams.detectFilename) {
        FILE* detectFilename = fopen(rawParams.detectFilename, "r");
        if (!detectFilename) {
            input_file_error(rawParams.detectFilename);
        }
        // close the file
        fclose(detectFilename);
    } // repeat
    if (rawParams.replaceImg) {
        FILE* replaceImg = fopen(rawParams.replaceImg, "r");
        if (!replaceImg) {
            input_file_error(rawParams.replaceImg);
        }
        fclose(replaceImg);
    } // repeat
    if (rawParams.output) {
        FILE* output = fopen(rawParams.output, "w");
        if (!output) {
            output_file_error(rawParams.output);
        }
        fclose(output);
    }
}

/* opens the connection to server */
Connection open_connection(const char* port)
{
    // init server struct to -1
    Connection server = {.send = -1, .receive = -1};
    struct addrinfo* ai = 0;
    struct addrinfo hints;

    memset(&hints, 0, sizeof(struct addrinfo));
    hints.ai_family = AF_INET; // ipv4
    hints.ai_socktype = SOCK_STREAM;

    int err;
    if ((err = getaddrinfo("localhost", port, &hints, &ai))) {
        freeaddrinfo(ai);
        fprintf(stderr, "%s\n", gai_strerror(err));
        connection_error(port);
    }

    int fd = socket(AF_INET, SOCK_STREAM, 0); // 0 == default protocol
    if (connect(fd, ai->ai_addr, sizeof(struct sockaddr))) {
        connection_error(port);
    }
    // fd is now connected
    // want to seperate streams (which can close idependantly)
    int fd2 = dup(fd);

    // can now send info to either fd e.g. fprintf(to, "hi")
    server.send = fd;
    server.receive = fd2;
    return server;
}

// FILE READING ////////////////////////////

// REF: See toolhistory.txt - no copied code
uint8_t* read_image(const char* filename, size_t* size)
{
    // checks if filename is openable and if not select stdin.
    FILE* file = filename ? fopen(filename, "rb") : stdin;
    // shouldnt have to error check as already checked file paths
    uint8_t* buffer = NULL; // init buffer
    size_t capacity = IMAGE_CAPACITY; // base capacity
    size_t length = 0;
    size_t n;
    buffer = malloc(capacity); // allocate the base capacity space
    while ((n = fread(buffer + length, 1, capacity - length, file)) > 0) {
        length += n;
        if (length == capacity) { // if reach max capacity - resize
            capacity *= 2; // double the capacity
            uint8_t* newBuffer = realloc(buffer, capacity); // realloc space
            buffer = newBuffer;
        }
    }
    if (file != stdin) {
        fclose(file);
    }
    *size = length;
    return buffer;
}

// IMAGE SENDING ///////////////////////////
/* loads the images into memory*/
InputImages load_images(RawParams params)
{
    // create empty struct
    InputImages images = {0};
    // read the detectFilename
    images.detectData = read_image(params.detectFilename, &images.detectSize);
    // if replaceImage was specified get that data aswell
    if (params.replaceImg) {
        images.replaceData = read_image(params.replaceImg, &images.replaceSize);
    }
    return images;
}

/* constructs the message to be sent to the server */
uint8_t* construct_message(InputImages images, size_t* size)
{
    // calculate the total size of what need to send
    size_t totalSize
            = NUM_PREFIX_BYTES + 1 + NUM_PREFIX_BYTES + images.detectSize;
    // if there is a replace image, then add that size aswell
    if (images.replaceData) {
        totalSize += NUM_PREFIX_BYTES + images.replaceSize;
    }
    // create the buffer now that we have the final size
    uint8_t* buffer = malloc(totalSize);
    // create pointer to keep where we are in the buffer
    uint8_t* pointer = buffer; // start at the start
    // copy the data in
    uint32_t prefix = PROTOCOL_PREFIX;
    memcpy(pointer, &prefix, FOUR_BYTES);
    // move pointer FOUR_BYTES bytes
    pointer += FOUR_BYTES;
    // set the operation bytes
    uint8_t operation = images.replaceData ? OP_REPLACE : OP_DETECT;
    memcpy(pointer, &operation, 1);
    pointer += 1;
    // set detect image size
    uint32_t detectSize = (uint32_t)images.detectSize;
    memcpy(pointer, &detectSize, FOUR_BYTES);
    pointer += FOUR_BYTES;
    // set detect image data
    memcpy(pointer, images.detectData, images.detectSize);
    pointer += images.detectSize;
    // if replacement image present, add it
    if (images.replaceData) {
        uint32_t replaceSize = (uint32_t)images.replaceSize;
        memcpy(pointer, &replaceSize, FOUR_BYTES);
        pointer += FOUR_BYTES;
        memcpy(pointer, images.replaceData, images.replaceSize);
        pointer += images.replaceSize;
    }
    *size = totalSize;
    return buffer;
}

/* writes a message to the server */
ssize_t write_to_server(int fd, const void* buffer, size_t count)
{
    // init values
    FILE* stream = fdopen(fd, "wb");
    if (!stream) {
        perror("fdopen");
        return -1;
    }
    size_t written = fwrite(buffer, 1, count, stream);
    if (written != count) {
        perror("fwrite");
    }

    if (fflush(stream) != 0) {
        perror("flush");
    }

    if (fd > 2) {
        fclose(stream);
    }
    return (ssize_t)written;
}

/* receives and parses data from server */
ServerResponse receive_data(int fd)
{
    uint8_t output[HEADER_SIZE];
    ServerResponse data = {0};
    FILE* stream = fdopen(fd, "rb");

    // read header
    if (fread(output, 1, sizeof(output), stream) != sizeof(output)) {
        unknown_receive_error();
    }

    // get prefix and check its valid
    uint32_t prefix;
    memcpy(&prefix, output, FOUR_BYTES);
    if (prefix != PROTOCOL_PREFIX) {
        unknown_receive_error();
    }

    // copy operation and size
    data.operation = output[FOUR_BYTES];
    memcpy(&data.size, &output[OPERATION_BYTE_NUM], FOUR_BYTES);
    // if the image data exists, allocate space and get it.
    if (data.size > 0) {
        data.payload = malloc(data.size);
        if (fread(data.payload, 1, data.size, stream) != data.size) {
            unknown_receive_error();
        }
    }

    return data;
}

/* handles receiving data from server */
void handle_receive(ServerResponse data, const char* outputFile)
{
    // if got output_image operation handle
    if (data.operation == OP_OUTPUT) {
        FILE* out = outputFile ? fopen(outputFile, "wb") : stdout;
        // write it
        fwrite(data.payload, 1, data.size, out);
        // if output file was specified, close that file
        if (outputFile) {
            fclose(out);
        }
        // if server reported an error - handle
    } else if (data.operation == OP_ERROR) {
        receive_error((char*)data.payload, data.size);
        // something else went wrong
    } else {
        unknown_receive_error();
    }
}

// MAIN ////////////////////////////////////
int main(int argc, char* argv[])
{
    // parse and check commandline args
    RawParams rawParams = parse_commandline(argc, argv);
    check_param_files(rawParams);
    // connect to server on designated port
    Connection server = open_connection(rawParams.port);

    // load the images into struct for use
    InputImages images = load_images(rawParams);

    // construct the message
    size_t messageSize;
    uint8_t* message = construct_message(images, &messageSize);
    // send the message
    write_to_server(server.send, message, messageSize);
    // await response
    ServerResponse data = receive_data(server.receive);
    // handle response
    handle_receive(data, rawParams.output);
    return 0;
}
