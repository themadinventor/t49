/* The USB bootloader. It starts the firmware, which is linked by flash.ld. */
MEMORY {
  CODE (rx)  : ORIGIN = 0x08000000, LENGTH = 8K
  RAM  (rwx) : ORIGIN = 0x20000000, LENGTH = 20K - 16
}
INCLUDE sections.ld
