/* Everything in RAM; loaded and started by tools/t49.py. Data follows the code. */
MEMORY {
  RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 20K - 16
}
REGION_ALIAS("CODE", RAM)
INCLUDE sections.ld
