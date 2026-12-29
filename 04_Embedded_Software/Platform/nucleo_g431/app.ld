/* Application: 104 KB behind the bootloader; the last 4 KB hold the NVM */
MEMORY
{
  RAM (xrw)  : ORIGIN = 0x20000000, LENGTH = 32K
  FLASH (rx) : ORIGIN = 0x08004000, LENGTH = 104K
}
INCLUDE sections.ld
