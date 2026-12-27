/* Everything in RAM; loaded and started by tools/t49.py. */
MEMORY {
  CODE (rwx) : ORIGIN = 0x20000000, LENGTH = 6K
  RAM  (rwx) : ORIGIN = 0x20001800, LENGTH = 14K
}
INCLUDE sections.ld
