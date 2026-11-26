#ifndef PC_SAVE_FILE_IO_H
#define PC_SAVE_FILE_IO_H

#include <stddef.h>

int pc_save_file_exists(void);
int pc_save_file_read(size_t offset, void *buffer, size_t nbytes);
int pc_save_file_write(size_t offset, const void *buffer, size_t nbytes);

#endif
