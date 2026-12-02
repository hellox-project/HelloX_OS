#include "curl_setup.h"
/* strerror stub for HelloX */
const char *hx_strerror(int errnum) {
    switch(errnum) {
        case 0: return "No error";
        case 1: return "Operation not permitted";
        case 2: return "No such file or directory";
        case 3: return "No such process";
        case 4: return "Interrupted system call";
        case 5: return "I/O error";
        case 11: return "Resource temporarily unavailable";
        case 12: return "Cannot allocate memory";
        case 13: return "Permission denied";
        case 22: return "Invalid argument";
        case 98: return "Address already in use";
        case 99: return "Cannot assign requested address";
        case 104: return "Connection reset by peer";
        case 107: return "Transport endpoint is not connected";
        case 110: return "Connection timed out";
        case 111: return "Connection refused";
        case 113: return "No route to host";
        case 115: return "Operation now in progress";
        default: return "Unknown error";
    }
}
