# This uses asm6809 from
# http://www.6809.org.uk/asm6809/dl/2.3/
AS = asm6809
# VXE builds show "SW=V1.02.<VXE_SW_PATCH>" on the title screen; the stm32 Makefile exports both. Unset, the menu is stock.
VXE ?= 0
VXE_SW_PATCH ?= 0

default: docker

docker-build: Dockerfile
	docker build . -t asm6809

all: docker

docker:
	docker run --rm -v "$(CURDIR)":/build -u `id -u ${USER}`:`id -g ${USER}` asm6809 make menu.bin VXE=$(VXE) VXE_SW_PATCH=$(VXE_SW_PATCH)

menu.bin: menu.asm
	$(AS) -d VXE=$(VXE) -d VXE_SW_PATCH=$(VXE_SW_PATCH) -B -o $@ $^

clean:
	rm -f menu.bin

copy: menu.bin
	sudo mount /dev/sde1 /mnt
	sudo cp menu.bin /mnt
	sudo umount /mnt
