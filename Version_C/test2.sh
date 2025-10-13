pwd
rm -f *.txt
echo "aaaaaaaaaacaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n" >> proba.txt
cd ..
cd Guest
make clean
make
cd ..
cd Version_C
make clean
make
./mini_hypervisor --memory 8 --page 4 --guest ../Guest/guest3.img ../Guest/guest4.img --file proba.txt majmun.txt