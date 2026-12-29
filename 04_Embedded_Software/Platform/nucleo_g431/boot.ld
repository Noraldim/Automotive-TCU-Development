/* Bootloader: first 16 KB */
MEMORY
{
  RAM (xrw)  : ORIGIN = 0x20000000, LENGTH = 32K
  FLASH (rx) : ORIGIN = 0x08000000, LENGTH = 16K
}
INCLUDE sections.ld
