CC = gcc
LD = ld
CFLAGS = -m64 -ffreestanding -fno-pic
LDFLAGS = -T guest.ld

GUESTS = guest guest2 guest3 guest4 guest5 guest6
OBJS = $(GUESTS:=.o)
IMGS = $(GUESTS:=.img)

all: $(IMGS)

# Pravilo za kreiranje .o iz .c
%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

# Pravilo za kreiranje .img iz .o, svi koriste isti guest.ld
%.img: %.o
	$(LD) $(LDFLAGS) $< -o $@

clean:
	rm -f $(OBJS) $(IMGS)
