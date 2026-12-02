static const char* err_msgs[] = {
    [0] = "Success",
    [1] = "EPERM",
    [2] = "ENOENT",
    [11] = "EAGAIN",
    [22] = "EINVAL",
    [105] = "ENOBUFS",
    [107] = "ENOTCONN",
    [114] = "EALREADY",
    [115] = "EINPROGRESS",
    [118] = "ENOTSOCK",
    [119] = "EDESTADDRREQ",
    [128] = "EISCONN",
};
char* strerror(int errnum) {
    if (errnum >= 0 && errnum < 128 && err_msgs[errnum]) return (char*)err_msgs[errnum];
    return (char*)"Unknown error";
}
