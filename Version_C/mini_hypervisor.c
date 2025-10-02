// Prevođenje:
//    make
// Pokretanje:
//    ./kvm_zadatak3 guest.img
//
// Koristan link: https://www.kernel.org/doc/html/latest/virt/kvm/api.html
//                https://docs.amd.com/v/u/en-US/24593_3.43
//
// Zadatak: Omogućiti ispravno izvršavanje gost C programa. Potrebno je pokrenuti gosta u long modu.
//          Podržati stranice veličine 4KB i 2MB.
//

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <string.h>
#include <stdint.h>
#include <linux/kvm.h>
#include <string.h>
#include <pthread.h>
#include <semaphore.h>


#define GUEST_START_ADDR 0x0 // Početna adresa za učitavanje gosta

// PDE bitovi
#define PDE64_PRESENT (1u << 0)
#define PDE64_RW (1u << 1)
#define PDE64_USER (1u << 2)
#define PDE64_PS (1u << 7)

// CR4 i CR0
#define CR0_PE (1u << 0)
#define CR0_PG (1u << 31)
#define CR4_PAE (1u << 5)

#define EFER_LME (1u << 8)
#define EFER_LMA (1u << 10)

char sharedFiles[8][256];
int sharedFilesCount = 0;
sem_t mutex;

struct vm {
	int kvm_fd;
	int vm_fd;
	int vcpu_fd;
	char *mem;
	size_t mem_size;
	struct kvm_run *run;
	int run_mmap_size;
};

struct threadData{
	int id;
	int pageArg;
	int memArg;
	int memSize;
	char* guestName;
};

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct fd_node {
    char *name;               // ime fajla
    FILE *kvmFd;              // pokazivač na fajl (na hostu)
    int guestFd;              // guest vidi ovaj FD
    char mode;                // mod otvaranja (r/w/a)
    int shared;               // indikator da li je fajl deljen
    struct fd_node *next;     // sledeći u listi
    struct fd_node *prev;     // prethodni u listi
};

struct fd_list {
    struct fd_node *head;
    struct fd_node *tail;
};

/// Inicijalizacija liste
static void init_fd_list(struct fd_list *list) {
    if (!list) return;
    list->head = NULL;
    list->tail = NULL;
}

/// Dodavanje novog čvora u listu
static void add_fd(struct fd_list *list, const char *name, FILE *kvmFd, int guestFd, char mode, int shared) {
    if (!list || !name || !kvmFd) return;

    struct fd_node *node = malloc(sizeof(struct fd_node));
    if (!node) return;

    node->name = malloc(strlen(name) + 1);
    if (!node->name) {
        return;
    }
    strcpy(node->name, name);

    node->kvmFd = kvmFd;
    node->guestFd = guestFd;
    node->mode = mode;
    node->shared = shared;
    node->next = NULL;
    node->prev = list->tail;

    if (list->tail)
        list->tail->next = node;
    else
        list->head = node;

    list->tail = node;
}

/// Pronalazi node po imenu fajla
static struct fd_node* find_fd_by_name(struct fd_list *list, const char *name) {
    if (!list || !name) return NULL;
    struct fd_node *cur = list->head;
    while (cur) {
        if (strcmp(cur->name, name) == 0)
            return cur;
        cur = cur->next;
    }
    return NULL;
}

/// Pronalazi node po guestFd
static struct fd_node* find_fd_by_guestFd(struct fd_list *list, int guestFd) {
    if (!list) return NULL;
    struct fd_node *cur = list->head;
    while (cur) {
        if (cur->guestFd == guestFd)
            return cur;
        cur = cur->next;
    }
    return NULL;
}

/// Uklanja node iz liste po guestFd
static void delete_fd_by_guestFd(struct fd_list *list, int guestFd) {
    if (!list) return;
    struct fd_node *cur = find_fd_by_guestFd(list, guestFd);
    if (!cur) return;

    if (cur->prev)
        cur->prev->next = cur->next;
    else
        list->head = cur->next;

    if (cur->next)
        cur->next->prev = cur->prev;
    else
        list->tail = cur->prev;

    if (cur->kvmFd)
        fclose(cur->kvmFd);

}

/// Oslobađa celu listu
static void free_fd_list(struct fd_list *list) {
    if (!list) return;
    struct fd_node *cur = list->head;
    while (cur) {
        struct fd_node *next = cur->next;
        if (cur->kvmFd)
            fclose(cur->kvmFd);
        cur = next;
    }
    list->head = list->tail = NULL;
}



int vm_init(struct vm *v, size_t mem_size)
{
	struct kvm_userspace_memory_region region;	

	memset(v, 0, sizeof(*v));
	v->kvm_fd = v->vm_fd = v->vcpu_fd = -1;
	v->mem = MAP_FAILED;
	v->run = MAP_FAILED;
	v->run_mmap_size = 0;
	v->mem_size = mem_size;

	v->kvm_fd = open("/dev/kvm", O_RDWR);
	if (v->kvm_fd < 0) {
		perror("open /dev/kvm");
		return -1;
	}

    int api = ioctl(v->kvm_fd, KVM_GET_API_VERSION, 0);
    if (api != KVM_API_VERSION) {
        printf("KVM API mismatch: kernel=%d headers=%d\n", api, KVM_API_VERSION);
        return -1;
    }

	v->vm_fd = ioctl(v->kvm_fd, KVM_CREATE_VM, 0);
	if (v->vm_fd < 0) {
		perror("KVM_CREATE_VM");
		return -1;
	}

	v->mem = mmap(NULL, mem_size, PROT_READ | PROT_WRITE,
		   MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (v->mem == MAP_FAILED) {
		perror("mmap mem");
		return -1;
	}

	region.slot = 0;
	region.flags = 0;
	region.guest_phys_addr = 0;
	region.memory_size = v->mem_size;
	region.userspace_addr = (uintptr_t)v->mem;
    if (ioctl(v->vm_fd, KVM_SET_USER_MEMORY_REGION, &region) < 0) {
		perror("KVM_SET_USER_MEMORY_REGION");
        return -1;
	}

	v->vcpu_fd = ioctl(v->vm_fd, KVM_CREATE_VCPU, 0);
    if (v->vcpu_fd < 0) {
		perror("KVM_CREATE_VCPU");
        return -1;
	}

	v->run_mmap_size = ioctl(v->kvm_fd, KVM_GET_VCPU_MMAP_SIZE, 0);
    if (v->run_mmap_size <= 0) {
		perror("KVM_GET_VCPU_MMAP_SIZE");
		return -1;
	}

	v->run = mmap(NULL, v->run_mmap_size, PROT_READ | PROT_WRITE,
			     MAP_SHARED, v->vcpu_fd, 0);
	if (v->run == MAP_FAILED) {
		perror("mmap kvm_run");
		return -1;
	}

	return 0;
}

void vm_destroy(struct vm *v) {
	if (v->run && v->run != MAP_FAILED) {
		munmap(v->run, (size_t)v->run_mmap_size);
		v->run = MAP_FAILED;
	}

	if(v->mem && v->mem != MAP_FAILED) {
		munmap(v->mem, v->mem_size);
		v->mem = MAP_FAILED;
	}

	if (v->vcpu_fd >= 0) {
		close(v->vcpu_fd);
		v->vcpu_fd = -1;
	}

	if (v->vm_fd >= 0) {
		close(v->vm_fd);
		v->vm_fd = -1;
	}

	if (v->kvm_fd >= 0) {
		close(v->kvm_fd);
		v->kvm_fd = -1;
	}
}

static void setup_segments_64(struct kvm_sregs *sregs)
{
	// .selector = 0x8,
	struct kvm_segment code = {
		.base = 0,
		.limit = 0xffffffff,
		.present = 1, // Prisutan ili učitan u memoriji
		.type = 11, // Code: execute, read, accessed
		.dpl = 0, // Descriptor Privilage Level: 0 (0, 1, 2, 3)
		.db = 0, // Default size - ima vrednost 0 u long modu
		.s = 1, // Code/data tip segmenta
		.l = 1, // Long mode - 1
		.g = 1, // 4KB granularnost
	};
	struct kvm_segment data = code;
	data.type = 3; // Data: read, write, accessed
	data.l = 0;
	// data.selector = 0x10; // Data segment selector

	sregs->cs = code;
	sregs->ds = sregs->es = sregs->fs = sregs->gs = sregs->ss = data;
}


static void setup_long_mode(struct vm *v, struct kvm_sregs *sregs, int pageArg, int memArg)
{
    uint64_t pml4_addr = 0x1000; 
    uint64_t *pml4 = (void *)(v->mem + pml4_addr);
    uint64_t pdpt_addr = 0x2000;
    uint64_t *pdpt = (void *)(v->mem + pdpt_addr);
    uint64_t pd_addr = 0x3000;
    uint64_t *pd = (void *)(v->mem + pd_addr);
    pml4[0] = PDE64_PRESENT | PDE64_RW | PDE64_USER | pdpt_addr;
    pdpt[0] = PDE64_PRESENT | PDE64_RW | PDE64_USER | pd_addr;
    if(pageArg == 4){
        uint64_t page = 0;
        uint64_t pt1_addr = 0x4000;
        uint64_t *pt = (void *)(v->mem + pt1_addr);
        uint64_t pt2_addr = 0x5000;
        uint64_t *pt2 = (void *)(v->mem + pt2_addr);

        uint64_t pt3_addr = 0x6000;
        uint64_t *pt3 = (void *)(v->mem + pt3_addr);

        uint64_t pt4_addr = 0x7000;
        uint64_t *pt4 = (void *)(v->mem + pt4_addr);

        

        pd[0] = PDE64_PRESENT | PDE64_RW | PDE64_USER | pt1_addr;
        pt[0] = GUEST_START_ADDR | PDE64_PRESENT | PDE64_RW | PDE64_USER;
        
        for(int i = 1; i < 512; i++) {
            pt[i] = page | PDE64_PRESENT | PDE64_RW | PDE64_USER;
            page += 0x1000;
        }

        if (memArg >= 4) {
            pd[1] = PDE64_PRESENT | PDE64_RW | PDE64_USER | pt2_addr;
            for (int i = 0; i < 512; i++) {
                pt2[i] = page | PDE64_PRESENT | PDE64_RW | PDE64_USER;
                page += 0x1000;
            }
        }

        if (memArg == 8) {
            pd[2] = PDE64_PRESENT | PDE64_RW | PDE64_USER | pt3_addr;
            for (int i = 0; i < 512; i++) {
                pt3[i] = page | PDE64_PRESENT | PDE64_RW | PDE64_USER;
                page += 0x1000;
            }
            pd[3] = PDE64_PRESENT | PDE64_RW | PDE64_USER | pt4_addr;
            for (int i = 0; i < 512; i++) {
                pt4[i] = page | PDE64_PRESENT | PDE64_RW | PDE64_USER;
                page += 0x1000;
            }
        }
    }

    else { 
		int page_count = memArg / 2;
		for (int i = 0; i < page_count; i++){
            pd[i] =  PDE64_PRESENT | PDE64_RW | PDE64_USER | PDE64_PS | i * 2u * 1024u * 1024u;
        }

    }
    sregs->cr3  = pml4_addr; 
    sregs->cr4  = CR4_PAE; 
    sregs->cr0  = CR0_PE | CR0_PG; 
    sregs->efer = EFER_LME | EFER_LMA; 
    setup_segments_64(sregs);

	
}

int load_guest_image(struct vm *v, const char *image_path, uint64_t load_addr) {
	FILE *f = fopen(image_path, "rb");
	if (!f) {
		perror("Failed to open guest image");
		return -1;
	}

	if (fseek(f, 0, SEEK_END) < 0) {
		perror("Failed to seek to end of guest image");
		fclose(f);
		return -1;
	}

	long fsz = ftell(f);
	if (fsz < 0) {
		perror("Failed to get size of guest image");
		fclose(f);
		return -1;
	}
	rewind(f);

	if((uint64_t)fsz > v->mem_size - load_addr) {
		printf("Guest image is too large for the VM memory\n");
		fclose(f);
		return -1;
	}

	if (fread((uint8_t*)v->mem + load_addr, 1, (size_t)fsz, f) != (size_t)fsz) {
		perror("Failed to read guest image");
		fclose(f);
		return -1;
	}
	fclose(f);

	return 0;
}

int is_shared_file(const char *inputBuffer) {
	
    for (int i = 0; i < sharedFilesCount; i++) {
		printf("%s\n", sharedFiles[i]);
        if (strcmp(sharedFiles[i], inputBuffer) == 0) {
            return 1; // našli smo fajl u listi
        }
    }
    return 0; // nije pronađen
}

static void outb(uint16_t port, uint8_t value) {
    asm volatile("outb %0,%1" : : "a"(value), "Nd"(port) : "memory");
}

int threadWrapper(void* args){
	struct fd_list descriptorsList;
	init_fd_list(&descriptorsList);
	struct vm v;
	struct kvm_sregs sregs;
	struct kvm_regs regs;
	int stop = 0;
	int ret = 0;
	FILE* img;
	char inputBuffer[255];
	int receiving = 0;
	int bufferIter = 0;
	int bufferLen = 0;
	int operation = 0;
	int file_data;
	int guestFD = 1;
	int reading = 0;
	//operation = 1 -> fopen()

	struct threadData *data = (struct threadData*)args;

    printf("Thread for guest: %s (mem=%d, page=%d)\n",
           data->guestName, data->memArg, data->pageArg);
	
	size_t MEM_SIZE = data->memSize;
	int pageArg = data->pageArg;
	int memArg = data->memArg;
	char* guestImage = data->guestName;
	int threadId = data->id;
	uint8_t sendData = 0;
	int closingDescriptor = 0;

	if (vm_init(&v, MEM_SIZE)) {
		printf("Failed to init the VM\n");
		return 1;
	}

	if (ioctl(v.vcpu_fd, KVM_GET_SREGS, &sregs) < 0) {
		perror("KVM_GET_SREGS");
		vm_destroy(&v);
		return 1;
	}

	setup_long_mode(&v, &sregs, pageArg, memArg);

    if (ioctl(v.vcpu_fd, KVM_SET_SREGS, &sregs) < 0) {
		perror("KVM_SET_SREGS");
		vm_destroy(&v);
		return 1;
	}
	if (load_guest_image(&v, guestImage, GUEST_START_ADDR) < 0) {
		printf("Failed to load guest image\n");
		vm_destroy(&v);
		return 1;
	}

	memset(&regs, 0, sizeof(regs));
	regs.rflags = 0x2;
	
	regs.rip = 0; 
	regs.rsp = (memArg << 20); 



	if (ioctl(v.vcpu_fd, KVM_SET_REGS, &regs) < 0) {
		perror("KVM_SET_REGS");
		return 1;
	}

	while(stop == 0) {
		ret = ioctl(v.vcpu_fd, KVM_RUN, 0);
		if (ret == -1) {
			printf("KVM_RUN failed\n");
			vm_destroy(&v);
			return 1;
		}

		switch (v.run->exit_reason) {
			case KVM_EXIT_IO:
				
				if (v.run->io.direction == KVM_EXIT_IO_OUT && v.run->io.port == 0xE9) {
					char *p = (char *)v.run;
					printf("%c", *(p + v.run->io.data_offset));

					char data = p + v.run->io.data_offset;
					if(data == 0xff){
						printf("THREAD %d: ", threadId);
						printf("gost zeli da otvori fajl\n");
					}
				}

				if (v.run->io.direction == KVM_EXIT_IO_IN && v.run->io.port == 0x278) {
					char *p = (char *)v.run;
					uint8_t value = sendData;                 
					*(uint8_t *)(p + v.run->io.data_offset) = value;
					printf("THREAD %d: ", threadId);
					printf("Gost trazi podatak -> poslat 0x%X\n", value);
				}
				
				///primio nesto za fajl wuu
				if (v.run->io.direction == KVM_EXIT_IO_OUT && v.run->io.port == 0x278) {
					char *p = (char *)v.run;
					uint8_t data = *(p + v.run->io.data_offset);

					if(closingDescriptor == 1){
						struct fd_node *node = find_fd_by_guestFd(&descriptorsList, data);
						if (!node) {
							printf("THREAD %d: ", threadId);
							printf("Greska: ne postoji fd %d u listi!\n", data);
							sendData = 1;
							closingDescriptor = 0;
							continue;
						}
						delete_fd_by_guestFd(&descriptorsList, data);
						printf("THREAD %d: ", threadId);
						printf("zatvoren\n");
						closingDescriptor = 0;

					}

					if(reading == 1){
						struct fd_node *node = find_fd_by_guestFd(&descriptorsList, data);
						if (!node) {
							printf("THREAD %d: ", threadId);
							printf("Greska: ne postoji fd %d u listi!\n", data);
							sendData = 1;
							reading = 0;
							continue;
						}
						char c = fgetc(node->kvmFd);
						sendData = c;
						printf("THREAD %d: procitan karakter %c \n", threadId, c);
						
						reading = 0;
					}

					if(receiving == 1){
						if(bufferLen == 0)
						{
							memset(inputBuffer, 0, strlen(inputBuffer));
							bufferLen = data;
							if(operation <3)
								bufferLen++;   //we need one more character for mode
						}
							
						else{
							inputBuffer[bufferIter++] = (char) data;
							if(bufferIter == bufferLen)
							{					
								printf("THREAD %d: ", threadId);		
								printf("Received data:%s\n ",inputBuffer);
								if(operation == 1)
								{
									char mod = inputBuffer[bufferIter-1];
									inputBuffer[bufferIter-1] = '\0';
									char mode[2];
									mode[0] = mod;
									mode[1] = '\0';
									FILE* f;
									if(is_shared_file(inputBuffer) != 1)
									{
										char uniqueName[256]; 
    									snprintf(uniqueName, sizeof(uniqueName), "%lu_%s", (unsigned long)threadId, inputBuffer);
										f = fopen(uniqueName, mode);
										printf("THREAD %d: ", threadId); 
										printf("lokalni fajl\n");

										if (!f) perror("fopen failed");
										else{
											add_fd(&descriptorsList,uniqueName,f,guestFD++,mod,0);
											printf("THREAD %d: ", threadId);
											printf("uspesno dodat%d\n",guestFD-1);
											sendData = guestFD - 1;
											
										}
									}
									else{
										f = fopen(inputBuffer, mode);
										printf("THREAD %d: ", threadId);
										printf("deljeni fajl\n");

										if (!f) perror("fopen failed");
										else{
										add_fd(&descriptorsList,inputBuffer,f,guestFD++,mod,1);
										printf("THREAD %d: ", threadId);
										printf("uspesno dodat%d\n",guestFD-1);
										sendData = guestFD - 1;
										}
									}
									
									operation = 0;
									receiving = 0;
									bufferLen = 0;
									receiving = 0;
									bufferIter = 0;
									inputBuffer[0] = '\0';
								}
								if (operation == 2) {
									int fd = (int) (inputBuffer[bufferIter - 1]);
									inputBuffer[bufferIter - 1] = '\0';

									struct fd_node *node = find_fd_by_guestFd(&descriptorsList, fd);
									if (!node) {
										printf("THREAD %d: ", threadId);
										printf("Greska: ne postoji fd %d u listi!\n", fd);
										sendData = 1;
										continue;
									}

									FILE *f = NULL;

									if (node->mode == 'r') {
										printf("THREAD %d: ", threadId);
										printf("Korisnik je pokusao da pise, ali je fajl otvoren u read modu!\n");
										sendData = 1;
										continue;
									}

									// Ako je deljeni fajl
									if (node->shared == 1) {
										printf("THREAD %d: ", threadId);
										printf("Detektovan deljeni fajl: %s\n", node->name);

										char uniqueName[256];
										snprintf(uniqueName, sizeof(uniqueName), "%lu_%s", (unsigned long)threadId, node->name);

										f = fopen(uniqueName, "w");
										if (!f) {
											perror("fopen failed");
											sendData = 1;
											continue;
										}

										// obrisemo stari deljeni entry
										delete_fd_by_guestFd(&descriptorsList, fd);

										// dodamo lokalnu kopiju
										add_fd(&descriptorsList, uniqueName, f, fd, 'w', 0);
										printf("THREAD %d: ", threadId);
										printf("Uspesno dodata lokalna kopija za fd %d -> %s\n", fd, uniqueName);
									} 
									else {
										f = node->kvmFd;
									}

									if (!f) {
										printf("THREAD %d: ", threadId);
										printf("Greska: FILE* je NULL za fd=%d\n", fd);
										sendData = 1;
										continue;
									}

									// Upisujemo podatke u fajl
									for (int i = 0; i < bufferIter - 1; i++) {
										fputc(inputBuffer[i], f);
									}
									fflush(f);

									// reset stanja
									memset(inputBuffer, 0, sizeof(inputBuffer));
									bufferIter = 0;
									sendData = 0;
									printf("THREAD %d: ", threadId);	
									printf("Upis zavrsen za fd=%d \n", fd);

									operation = 0;
									receiving = 0;
									bufferLen = 0;
									receiving = 0;
									bufferIter = 0;
									inputBuffer[0] = '\0';
								}

								
							}
						}
					}

					else if (data == 0xFF) {  //receiving name command
						receiving = 1;
						operation = 1;
						printf("THREAD %d: ", threadId);
						printf("gost zeli da otvori fajl!\n");
						
					}
					else if (data == 0xFE){ //writing to file
						receiving = 1;
						operation = 2;
						printf("THREAD %d: ", threadId);
						printf("gost zeli da upise u fajl \n");
					} 
					else if (data == 0xFD){  //reading a character from file
						reading = 1;
						printf("THREAD %d: ", threadId);
						printf("Gost zeli da cita\n");
					}
					else if (data == 0xFC){  //fclose
						closingDescriptor = 1;
						printf("THREAD %d: ", threadId);
						printf("gost zeli da zatvori fajl\n");
					}
					else {
						printf("THREAD %d: ", threadId);
						printf("Nepoznata komanda: 0x%X\n", data);
					}
				}
				continue;
			case KVM_EXIT_HLT:
				printf("KVM_EXIT_HLT\n");
				stop = 1;
				break;
			case KVM_EXIT_SHUTDOWN:
				printf("Shutdown\n");
				stop = 1;
				break;
			default:
				printf("Default - exit reason: %d\n", v.run->exit_reason);
				break;
    	}
  	}

	vm_destroy(&v);
}


int main(int argc, char *argv[])
{
	sem_init(&mutex, 0, 1);

    if (argc < 7) {
    perror("Invalid usage; Usage: %s --memory N --page N --guest FILE\n");
    return 1;
    }


    int MEM_SIZE = 1u * 1024u * 1024u; 

    //dodavanje citanja argumenata
    

    int memorySet = 0;
    int pageSet = 0;
    int guestSet = 0;
    char* guestImage;
    int pageArg = 0;
    int memArg = 0;
	char guestImages[8][256];
	int guestCount = 0;
	int guestStart = 0;
	int fileStart = 0;
    
	if (strcmp(argv[1], "--memory") == 0 || strcmp(argv[1], "-m") == 0 && memorySet == 0)
	{
		memArg = atoi(argv[2]);
		MEM_SIZE = MEM_SIZE * memArg;
		memorySet = 1;
	}
	else{
		perror("Invalid memory arguments\n");
		return 1;
	}

	if (strcmp(argv[3], "--page") == 0 || strcmp(argv[3], "-p") == 0 && pageSet == 0) {
		pageArg = atoi(argv[4]);
		pageSet = 1;
	} 
	else 
	{
		perror("Invalid page size arguments\n");
		return 1;
	}

	if (strcmp(argv[5], "--guest") == 0 || strcmp(argv[5], "-g") == 0 && guestSet == 0) {
		guestStart = 6;
	} 
	else 
	{
		perror("No guest arguments\n");
		return 1;
	}

	for (int i = guestStart; i < argc; i++) {
    	if (strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "--file") == 0) {
			fileStart = i;
        	break; 
    	}
		strncpy(guestImages[guestCount], argv[i], 255);
		guestImages[guestCount][255] = '\0'; 
		guestCount++;
		printf("Guest: %s\n", guestImages[guestCount-1]);
	}

	if(fileStart > 0)
	{
		for (int i = fileStart + 1; i<argc; i++){
		strncpy(sharedFiles[sharedFilesCount], argv[i], 255);
		sharedFiles[sharedFilesCount][255] = '\0';
		sharedFilesCount++;
		printf("File: %s\n", sharedFiles[sharedFilesCount-1]);
		}
	}
	
	
	pthread_t* threads = (pthread_t*) malloc(guestCount * sizeof(pthread_t));
	for(int i = 0; i<guestCount; i++){
		struct threadData *td =  malloc(sizeof(struct threadData));
		td->id = i;
		td->pageArg = pageArg;
		td->memArg = memArg;
		td->memSize = MEM_SIZE;
		td->guestName = guestImages[i];
		pthread_create(&threads[i], NULL, threadWrapper, (void*) td);
	}

	for(int i = 0; i<guestCount; i++){
		pthread_join(threads[i], NULL);
		//free(threads[i]);
	}

    
    

}