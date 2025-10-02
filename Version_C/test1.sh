pwd
rm -f *.txt
cd ..
cd Guest
make clean
make
cd ..
cd Version_C
make clean
make
./mini_hypervisor --memory 8 --page 2 --guest ../Guest/guest5.img ../Guest/guest6.img