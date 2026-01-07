#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <termios.h>
#include "make_tls_client.h"
#include "netconstants.h"
#include "constants.h"

static volatile int networkActive = 0;

volatile int waitingForResponse = 0;
pthread_mutex_t responseMutex = PTHREAD_MUTEX_INITIALIZER;

int powerLevel = 50;
int turnLevel = 50;

void setNonBlockingInput() {
    struct termios ttystate;
    tcgetattr(STDIN_FILENO, &ttystate);
    ttystate.c_lflag &= ~(ICANON | ECHO);
    ttystate.c_cc[VMIN] = 1;
    ttystate.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSANOW, &ttystate);
}

void resetTerminal() {
    struct termios ttystate;
    tcgetattr(STDIN_FILENO, &ttystate);
    ttystate.c_lflag |= (ICANON | ECHO);
    tcsetattr(STDIN_FILENO, TCSANOW, &ttystate);
}

void handleError(const char *buffer) {
    switch (buffer[1]) {
        case RESP_OK:
            printf("Command / Status OK\n");
            break;
        case RESP_BAD_PACKET:
            printf("BAD MAGIC NUMBER FROM ARDUINO\n");
            break;
        case RESP_BAD_CHECKSUM:
            printf("BAD CHECKSUM FROM ARDUINO\n");
            break;
        case RESP_BAD_COMMAND:
            printf("PI SENT BAD COMMAND TO ARDUINO\n");
            break;
        case RESP_BAD_RESPONSE:
            printf("PI GOT BAD RESPONSE FROM ARDUINO\n");
            break;
        default:
            printf("PI IS CONFUSED!\n");
    }

    pthread_mutex_lock(&responseMutex);
    waitingForResponse = 0;
    pthread_mutex_unlock(&responseMutex);
}

void handleStatus(const char *buffer) {
    int32_t data[16];
    memcpy(data, &buffer[1], sizeof(data));

    printf("\n ------- ALEX STATUS REPORT ------- \n\n");
    printf("Left Forward Ticks:\t\t%d\n", data[0]);
    printf("Right Forward Ticks:\t\t%d\n", data[1]);
    printf("Left Reverse Ticks:\t\t%d\n", data[2]);
    printf("Right Reverse Ticks:\t\t%d\n", data[3]);
    printf("Left Forward Ticks Turns:\t%d\n", data[4]);
    printf("Right Forward Ticks Turns:\t%d\n", data[5]);
    printf("Left Reverse Ticks Turns:\t%d\n", data[6]);
    printf("Right Reverse Ticks Turns:\t%d\n", data[7]);
    printf("Forward Distance:\t\t%d\n", data[8]);
    printf("Reverse Distance:\t\t%d\n", data[9]);
    printf("\n---------------------------------------\n\n");
}

void handleMessage(const char *buffer) {
    printf("MESSAGE FROM ALEX: %s\n", &buffer[1]);
}

void handleCommand(const char *buffer) {
}

void handleColor(const char *buffer){
    int32_t data[16];
    memcpy(data, &buffer[1], sizeof(data));

    printf("\n ------- ALEX COLOR REPORT ------- \n\n");
    if(data[0] < data[1]){
    	printf("Red\n");
	}
	else{
		printf("Green\n");
	}
    printf("R:\t\t%d\n", data[0]);
    printf("G:\t\t%d\n", data[1]);
    printf("\n---------------------------------------\n\n");	
}

void handleNetwork(const char *buffer, int len) {
    int type = buffer[0];
    switch (type) {
        case NET_ERROR_PACKET:
            handleError(buffer);
            break;
        case NET_STATUS_PACKET:
            handleStatus(buffer);
            break;
        case NET_MESSAGE_PACKET:
            handleMessage(buffer);
            break;
        case NET_COMMAND_PACKET:
            handleCommand(buffer);
            break;
        case NET_COLOR_PACKET:
        	handleColor(buffer);
        	break;
    }
}

void sendData(void *conn, const char *buffer, int len) {
    int c;
    printf("\nSENDING %d BYTES DATA\n\n", len);
    if (networkActive) {
        c = sslWrite(conn, buffer, len);
        networkActive = (c > 0);
    }
}

void *readerThread(void *conn) {
    char buffer[128];
    int len;

    while (networkActive) {
        len = sslRead(conn, buffer, sizeof(buffer));
        printf("read %d bytes from server.\n", len);
        networkActive = (len > 0);

        if (networkActive)
            handleNetwork(buffer, len);
    }

    printf("Exiting network listener thread\n");
    stopClient();
    EXIT_THREAD(conn);
    return NULL;
}

void *writerThread(void *conn) {
    int quit = 0;
    static char current_cmd = 0; 

    setNonBlockingInput(); 

    while (!quit) {
        char ch;

        pthread_mutex_lock(&responseMutex);
        int ignore = waitingForResponse;
        pthread_mutex_unlock(&responseMutex);

        if (!ignore && read(STDIN_FILENO, &ch, 1) > 0) {
            char buffer[10];
            int32_t params[2];

            buffer[0] = NET_COMMAND_PACKET;
            switch (ch) {
                case 'w':
                case 'W':
                    if (current_cmd == 'f') {
                        buffer[1] = 's';
                        params[0] = 0;
                        params[1] = 0;
                        current_cmd = 0;
                    } else {
                        buffer[1] = 'f';
                        params[0] = 0;
                        params[1] = powerLevel;
                        current_cmd = 'f';
                    }
                    memcpy(&buffer[2], params, sizeof(params));
                    sendData(conn, buffer, sizeof(buffer));
                    
                    pthread_mutex_lock(&responseMutex);
                    waitingForResponse = 1;
                    pthread_mutex_unlock(&responseMutex);
                    break;

                case 'a':
                case 'A':
                    if (current_cmd == 'l') {
                        buffer[1] = 's';
                        params[0] = 0;
                        params[1] = 0;
                        current_cmd = 0;
                    } else {
                        buffer[1] = 'l';
                        params[0] = 0;
                        params[1] = turnLevel;
                        current_cmd = 'l';
                    }
                    memcpy(&buffer[2], params, sizeof(params));
                    sendData(conn, buffer, sizeof(buffer));
                    pthread_mutex_lock(&responseMutex);
                    waitingForResponse = 1;
                    pthread_mutex_unlock(&responseMutex);
                    break;

                case 's':
                case 'S':
                    if (current_cmd == 'b') {
                        buffer[1] = 's';
                        params[0] = 0;
                        params[1] = 0;
                        current_cmd = 0;
                    } else {
                        buffer[1] = 'b';
                        params[0] = 0;
                        params[1] = powerLevel;
                        current_cmd = 'b';
                    }
                    memcpy(&buffer[2], params, sizeof(params));
                    sendData(conn, buffer, sizeof(buffer));
                    pthread_mutex_lock(&responseMutex);
                    waitingForResponse = 1;
                    pthread_mutex_unlock(&responseMutex);
                    break;

                case 'd':
                case 'D':
                    if (current_cmd == 'r') {
                        buffer[1] = 's';
                        params[0] = 0;
                        params[1] = 0;
                        current_cmd = 0;
                    } else {
                        buffer[1] = 'r';
                        params[0] = 0;
                        params[1] = turnLevel;
                        current_cmd = 'r';
                    }
                    memcpy(&buffer[2], params, sizeof(params));
                    sendData(conn, buffer, sizeof(buffer));
                    pthread_mutex_lock(&responseMutex);
                    waitingForResponse = 1;
                    pthread_mutex_unlock(&responseMutex);
                    break;

                case '|':
                    quit = 1;
                    break;
				case 'J':
				case 'j':
					params[0]=0;
					params[1]=0;
					memcpy(&buffer[2], params, sizeof(params));
					buffer[1] = ch;
					sendData(conn, buffer, sizeof(buffer));
					
                    pthread_mutex_lock(&responseMutex);
                    waitingForResponse = 1;
                    pthread_mutex_unlock(&responseMutex);
					break;
				case 'K':
				case 'k':
				    params[0]=0;
					params[1]=0;
					memcpy(&buffer[2], params, sizeof(params));
					buffer[1] = ch;
					sendData(conn, buffer, sizeof(buffer));
					
                    pthread_mutex_lock(&responseMutex);
                    waitingForResponse = 1;
                    pthread_mutex_unlock(&responseMutex);
					break;
				case 'G':
				case 'g':
					params[0]=0;
					params[1]=0;
					memcpy(&buffer[2], params, sizeof(params));
					buffer[1] = ch;
					sendData(conn, buffer, sizeof(buffer));
					
                    pthread_mutex_lock(&responseMutex);
                    waitingForResponse = 1;
                    pthread_mutex_unlock(&responseMutex);
					break;
				case 'v':
				case 'V':
					params[0]=0;
					params[1]=0;
					memcpy(&buffer[2], params, sizeof(params));
					buffer[1] = ch;
					sendData(conn, buffer, sizeof(buffer));
					
                    pthread_mutex_lock(&responseMutex);
                    waitingForResponse = 1;
                    pthread_mutex_unlock(&responseMutex);
					break;
				case ',':
				case '<':
					params[0]=0;
					params[1]=0;
					memcpy(&buffer[2], params, sizeof(params));
					buffer[1] = ch;
					sendData(conn, buffer, sizeof(buffer));
					
                    pthread_mutex_lock(&responseMutex);
                    waitingForResponse = 1;
                    pthread_mutex_unlock(&responseMutex);				
					break;
				case '.':
				case '>':
					params[0]=0;
					params[1]=0;
					memcpy(&buffer[2], params, sizeof(params));
					buffer[1] = ch;
					sendData(conn, buffer, sizeof(buffer));
					
                    pthread_mutex_lock(&responseMutex);
                    waitingForResponse = 1;
                    pthread_mutex_unlock(&responseMutex);				
					break;
				case 'e':
				case 'E':
					params[0]=0;
					params[1]=0;
					memcpy(&buffer[2], params, sizeof(params));
					buffer[1] = ch;
					sendData(conn, buffer, sizeof(buffer));
					
                    pthread_mutex_lock(&responseMutex);
                    waitingForResponse = 1;
                    pthread_mutex_unlock(&responseMutex);				
					break;
				case 'x':
				case 'X':
					params[0]=0;
					params[1]=0;
					memcpy(&buffer[2], params, sizeof(params));
					buffer[1] = ch;
					sendData(conn, buffer, sizeof(buffer));
					
                    pthread_mutex_lock(&responseMutex);
                    waitingForResponse = 1;
                    pthread_mutex_unlock(&responseMutex);				
					break;					
                
                case '1':
                case '2':
                case '3':
                case '4':
                case '5':
                case '6':
                case '7':
                case '8':
                case '9':
                    powerLevel = (ch - '0') * 10;
                    turnLevel = powerLevel;


                    printf("Power level set to %d\n", powerLevel);
                    printf("Turn level set to %d\n", turnLevel);
                    break;

                default:
                    break;
            }
        }
        usleep(50000);
    }

    resetTerminal();
    printf("Exiting keyboard thread\n");
    stopClient();
    EXIT_THREAD(conn);
    return NULL;
}

#define CA_CERT_FNAME "signing.pem"
#define CLIENT_CERT_FNAME "laptop.crt"
#define CLIENT_KEY_FNAME "laptop.key"
#define SERVER_NAME_ON_CERT "Yueliang"

void connectToServer(const char *serverName, int portNum) {
    createClient(serverName, portNum, 1, CA_CERT_FNAME, SERVER_NAME_ON_CERT, 1, CLIENT_CERT_FNAME, CLIENT_KEY_FNAME, readerThread, writerThread);
}

int main(int ac, char **av) {
    if (ac != 3) {
        fprintf(stderr, "\n\n%s <IP address> <Port Num>\n\n", av[0]);
        exit(-1);
    }

    networkActive = 1;
    connectToServer(av[1], atoi(av[2]));

    while (client_is_running());
    printf("\nMAIN exiting\n\n");
    return 0;
}
