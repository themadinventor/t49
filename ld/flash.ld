/* The firmware, after the 8K bootloader. Keep in step with src/image.h.
 * The last word of flash is left for the CRC that tools/addcrc.py appends. */
MEMORY {
  CODE (rx)  : ORIGIN = 0x08002000, LENGTH = 120K - 4
  RAM  (rwx) : ORIGIN = 0x20000000, LENGTH = 20K - 16
}
INCLUDE sections.ld
