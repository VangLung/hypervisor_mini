#include <stdint.h>

#define FILE_PORT 0x278

static void outb(uint16_t port, uint8_t value) {
    asm volatile("outb %0,%1" : : "a"(value), "Nd"(port) : "memory");
}

static int my_strlen(const char* s) {
    int len = 0;
    while (*s++) len++;
    return len;
}

static int host_fopen(const char* name, char mode) {
    static int guestFD = 1;
    int len = my_strlen(name);

    outb(FILE_PORT, 0xFF);
    outb(FILE_PORT, (uint8_t)len);
    for (int i = 0; i < len; i++) {
        outb(FILE_PORT, name[i]);
    }
    outb(FILE_PORT, mode);

    uint8_t fd;
    asm volatile ("inb %1, %0"
            : "=a"(fd)
            : "Nd"(0x0278)
            : "memory");
    
    return fd;
}

static void host_fwrite(const char* text, int fd) {
    int len = my_strlen(text);

    outb(FILE_PORT, 0xFE);
    outb(FILE_PORT, (uint8_t)len);

    for (int i = 0; i < len; i++) {
        outb(FILE_PORT, text[i]);
    }

    outb(FILE_PORT, (uint8_t)fd);

    uint8_t status;
    asm volatile ("inb %1, %0"
            : "=a"(status)
            : "Nd"(0x0278)
            : "memory");
    
    return status;
}

static char host_freadc(int fd) {
    outb(FILE_PORT, 0xFD); //komanda
    outb(FILE_PORT, fd);    //fajl deskriptor
    
    uint8_t ret;
    asm volatile ("inb %1, %0"
            : "=a"(ret)
            : "Nd"(0x0278)
            : "memory");
    
    return (char) ret;

    
}

static void host_fclose(int fd){
    outb(FILE_PORT, 0xFC);
    outb(FILE_PORT, fd);
}

void __attribute__((noreturn))
__attribute__((section(".start")))
_start(void) {
	int fd = host_fopen("majmun.txt", 'r');
    int fd2 = host_fopen("proba.txt", 'a');
    host_fwrite("idemo pernica", fd2);
    for(int i = 0; i<5; i++)
    {
        char c = host_freadc(fd);
        outb(0xE9,c);
    }
        
    host_fclose(fd);
    for (;;) {
        asm volatile("hlt");
    }
}
