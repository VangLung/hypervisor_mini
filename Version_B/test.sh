pwd
cd ..
cd Guest
make
cd ..
cd Version_B
make
./mini_hypervisor --memory 4 --page 2 --guest ../Guest/guest.img ../Guest/guest.img