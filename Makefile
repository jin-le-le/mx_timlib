# mx_timlib Makefile
#
# 静态库：
# $ make
#
# 清理：
# $ make clean

CC      ?= gcc
CFLAGS  ?= -Wall -Wextra -std=c99 -O2
AR      ?= ar
ARFLAGS = rcs

# 源文件
SRC     = mx_timlib.c
OBJ     = $(SRC:.c=.o)
LIB     = libmx_timlib.a

.PHONY: all clean

all: $(LIB)

$(LIB): $(OBJ)
	$(AR) $(ARFLAGS) $@ $^

%.o: %.c mx_timlib.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o $(LIB)