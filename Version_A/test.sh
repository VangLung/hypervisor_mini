pwd
cd ..
cd Guest
make
cd ..
cd Version_A
make
./mini_hypervisor --memory 8 --page 2 --guest ../Guest/guest.img ../Guest/guest.img