pwd
rm -f *.txt
echo "aaaaaaaaaacaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n" >> deljeni.txt
cd ..
cd Guest
make clean
make
cd ..
cd Version_C
make clean
make
./mini_hypervisor --memory 8 --page 4 --guest ../Guest/guest.img ../Guest/guest2.img ../Guest/guest3.img --file deljeni.txt