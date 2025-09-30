#include <stdint.h>

// I/O port za komunikaciju sa hostom
#define FILE_PORT 0x278

// Funkcija koja šalje bajt na I/O port
static void outb(uint16_t port, uint8_t value) {
    asm volatile("outb %0,%1" : : "a"(value), "Nd"(port) : "memory");
}

// Jednostavna funkcija strlen, jer freestanding nemamo <string.h>
static int my_strlen(const char* s) {
    int len = 0;
    while (*s++) len++;
    return len;
}

// Slanje komande hostu da otvori fajl i imena fajla
static void host_fopen(const char* name) {
    int len = my_strlen(name);

    // Pošalji signal hostu: 0xFF = "želim da otvorim fajl"
    outb(FILE_PORT, 0xFF);

    // Pošalji dužinu imena fajla
    outb(FILE_PORT, (uint8_t)len);

    // Pošalji svaki karakter imena fajla
    for (int i = 0; i < len; i++) {
        outb(FILE_PORT, name[i]);
    }
}

// Ulazna tačka programa
void __attribute__((noreturn))
__attribute__((section(".start")))
_start(void) {
    // Primer: šaljemo hostu ime fajla "tocak"
    host_fopen("tocak");

    // Beskonačna petlja
    for (;;) {
        asm volatile("hlt");
    }
}
