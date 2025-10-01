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
./mini_hypervisor --memory 8 --page 2 --guest ../Guest/guest2.img ../Guest/guest.img --file proba.txt majmun.txt