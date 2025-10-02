pwd
rm -f *.txt
echo "majmun voli bananu" >> majmun.txt
cd ..
cd Guest
make clean
make
cd ..
cd Version_C
make clean
make
./mini_hypervisor --memory 8 --page 2 --guest ../Guest/guest.img ../Guest/guest2.img --file proba.txt majmun.txt