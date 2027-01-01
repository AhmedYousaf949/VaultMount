/* Client side of the control socket: one JSON object per line each way. */
#pragma once
#include "util.h"

#define MAX_MESSAGE (8 * 1024 * 1024)

/* Sends req and returns the reply, or NULL when the service is not running.
 * Does not take ownership of req. */
json_object *client_call(json_object *req);

/* The saved login token keeps a user logged in after the window is reopened. */
void session_load(char *token, size_t n);
int session_save(const char *token); /* "" removes the file */

/* Reads one line. Returns malloc'd text or NULL. */
char *read_line_fd(int fd, size_t max);
int write_all_fd(int fd, const void *buf, size_t n);
