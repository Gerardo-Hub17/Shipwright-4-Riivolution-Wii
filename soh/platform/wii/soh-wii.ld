/*
 * Linker script de SoH para Wii: reparte el programa entre las dos memorias.
 *
 *   MEM1 (0x80000000, 24 MB, rapida): solo lo que esta en la lista de abajo: el
 *                                     codigo del juego (soh/src), el motor
 *                                     (libultraship) y las bibliotecas de la
 *                                     consola
 *   MEM2 (0x90000000, 64 MB, mas lenta): todo lo demas
 *
 * El reparto se hace por archivo. Para traer algo mas a MEM1 hay que agregar su
 * patron en las cuatro secciones .text, .rodata, .data y .bss. Antes conviene
 * mirar cuanto ocupa: el build de GitHub muestra la memoria por carpeta (ver
 * memory_map.py). Los datos pequenos (.sdata, .sbss, .sdata2) siempre van en MEM1.
 *
 * Un .dol normal no puede traer nada en MEM2: lo carga boot.dol (ver boot/).
 *
 * Basado en rvl.ld y libogc_common.ld de devkitppc-crtls 2.1.0.
 */

OUTPUT_ARCH(powerpc:common)
ENTRY(__app_start)

PROVIDE_HIDDEN( __isIPL = 0 );

PROVIDE_HIDDEN( __ppc_excpt_buf   = 0x800000d0 );
PROVIDE_HIDDEN( __ppc_excpt_table = 0x80003000 );

PROVIDE_HIDDEN( __Arena2Lo    = 0x90002000 );
PROVIDE_HIDDEN( __Arena2Hi    = 0x933e0000 );
PROVIDE_HIDDEN( __ipcbufferLo = 0x933e0000 );
PROVIDE_HIDDEN( __ipcbufferHi = 0x93400000 );

/* boot.dol ocupa desde aqui mientras carga: lo que se copia en MEM1 debe terminar antes */
__boot_base = 0x81180000;

MEMORY {
	mem1 (rwx) : ORIGIN = 0x80003f00, LENGTH = 0x81800000 - 0x80003f00
	/* Se dejan al menos 4 MB para el heap. pack_boot.py comprueba ademas que
	   quede sitio para la copia comprimida que usa boot.dol al arrancar */
	mem2 (rwx) : ORIGIN = 0x90002000, LENGTH = 0x93000000 - 0x90002000
}

PHDRS {
	text  PT_LOAD FLAGS(5);
	data  PT_LOAD FLAGS(6);
	bss   PT_LOAD;
	text2 PT_LOAD FLAGS(5);
	data2 PT_LOAD FLAGS(6);
	bss2  PT_LOAD;
}

SECTIONS {

	/* ================================================================== */
	/*   MEM1. Va primero: la primera regla que coincide se queda con la  */
	/*   seccion de entrada                                                */
	/* ================================================================== */

	.init : {
		*(.crt0 .crt0.*)
	} > mem1 :text = 0

	/* Code */
	.text : ALIGN_WITH_INPUT {
		KEEP( *(SORT_NONE(.init)) )
		*CMakeFiles/soh.dir/src/*(.text .text.* .gnu.linkonce.t.*)
		*CMakeFiles/soh.dir/platform/wii/WiiGX.*(.text .text.* .gnu.linkonce.t.*)
		*CMakeFiles/soh.dir/platform/wii/WiiGraphics.*(.text .text.* .gnu.linkonce.t.*)
		*libultraship.a:*(.text .text.* .gnu.linkonce.t.*)
		*libogc.a:*(.text .text.* .gnu.linkonce.t.*)
		*libsysbase.a:*(.text .text.* .gnu.linkonce.t.*)
		*libc.a:*(.text .text.* .gnu.linkonce.t.*)
		*libm.a:*(.text .text.* .gnu.linkonce.t.*)
		*libgcc.a:*(.text .text.* .gnu.linkonce.t.*)
		*libz.a:*(.text .text.* .gnu.linkonce.t.*)
		*libaesnd.a:*(.text .text.* .gnu.linkonce.t.*)
		*libopengx.a:*(.text .text.* .gnu.linkonce.t.*)
		*libwiiuse.a:*(.text .text.* .gnu.linkonce.t.*)
		*libbte.a:*(.text .text.* .gnu.linkonce.t.*)
		*crtbegin*.o(.text .text.* .gnu.linkonce.t.*)
		*crtend*.o(.text .text.* .gnu.linkonce.t.*)
		*ecrti.o(.text .text.* .gnu.linkonce.t.*)
		*ecrtn.o(.text .text.* .gnu.linkonce.t.*)
		*(.iplt .stub)
		KEEP( *(SORT_NONE(.fini)) )

		/* Ensure segment size is 32-byte aligned */
		. = ALIGN(32);
	} > mem1 :text = 0

	/* Read-only data */
	.rodata : {
		KEEP( *(.rodata.__sys_versioninfo) )

		*CMakeFiles/soh.dir/src/*(.rodata .rodata.* .gnu.linkonce.r.*)
		*CMakeFiles/soh.dir/platform/wii/WiiGX.*(.rodata .rodata.* .gnu.linkonce.r.*)
		*CMakeFiles/soh.dir/platform/wii/WiiGraphics.*(.rodata .rodata.* .gnu.linkonce.r.*)
		*libultraship.a:*(.rodata .rodata.* .gnu.linkonce.r.*)
		*libogc.a:*(.rodata .rodata.* .gnu.linkonce.r.*)
		*libsysbase.a:*(.rodata .rodata.* .gnu.linkonce.r.*)
		*libc.a:*(.rodata .rodata.* .gnu.linkonce.r.*)
		*libm.a:*(.rodata .rodata.* .gnu.linkonce.r.*)
		*libgcc.a:*(.rodata .rodata.* .gnu.linkonce.r.*)
		*libz.a:*(.rodata .rodata.* .gnu.linkonce.r.*)
		*libaesnd.a:*(.rodata .rodata.* .gnu.linkonce.r.*)
		*libopengx.a:*(.rodata .rodata.* .gnu.linkonce.r.*)
		*libwiiuse.a:*(.rodata .rodata.* .gnu.linkonce.r.*)
		*libbte.a:*(.rodata .rodata.* .gnu.linkonce.r.*)
		*crtbegin*.o(.rodata .rodata.* .gnu.linkonce.r.*)
		*crtend*.o(.rodata .rodata.* .gnu.linkonce.r.*)
		*ecrti.o(.rodata .rodata.* .gnu.linkonce.r.*)
		*ecrtn.o(.rodata .rodata.* .gnu.linkonce.r.*)
		*(.rodata1)

		*(.fixup)
		*(.got1)
		*(.got2)
		*(.branch_lt)
		*(.got)
		*(.plt)
	} > mem1 :data = 0

	/* Small read-only data */
	.sdata2 : ALIGN_WITH_INPUT {
		*(.sdata2 .sdata2.* .gnu.linkonce.s2.*)
		*(.sbss2 .sbss2.* .gnu.linkonce.sb2.*)
	} > mem1 :data = 0

	/* Table of global constructors */
	.ctors : ALIGN_WITH_INPUT {
		KEEP( *ecrti.o(.ctors) )
		KEEP( *crtbegin.o(.ctors) )
		KEEP( *crtbegin?.o(.ctors) )
		KEEP( *(EXCLUDE_FILE(*ecrtn.o *crtend.o *crtend?.o) .ctors) )
		KEEP( *(SORT_BY_NAME(.ctors.*)) )
		KEEP( *(SORT_NONE(.ctors)) )
	} > mem1 :data = 0

	/* Table of global destructors */
	.dtors : ALIGN_WITH_INPUT {
		KEEP( *ecrti.o(.dtors) )
		KEEP( *crtbegin.o(.dtors) )
		KEEP( *crtbegin?.o(.dtors) )
		KEEP( *(EXCLUDE_FILE(*ecrtn.o *crtend.o *crtend?.o) .dtors) )
		KEEP( *(SORT_BY_NAME(.dtors.*)) )
		KEEP( *(SORT_NONE(.dtors)) )
	} > mem1 :data = 0

	.data : ALIGN_WITH_INPUT {
		*CMakeFiles/soh.dir/src/*(.data .data.* .gnu.linkonce.d.*)
		*CMakeFiles/soh.dir/platform/wii/WiiGX.*(.data .data.* .gnu.linkonce.d.*)
		*CMakeFiles/soh.dir/platform/wii/WiiGraphics.*(.data .data.* .gnu.linkonce.d.*)
		*libultraship.a:*(.data .data.* .gnu.linkonce.d.*)
		*libogc.a:*(.data .data.* .gnu.linkonce.d.*)
		*libsysbase.a:*(.data .data.* .gnu.linkonce.d.*)
		*libc.a:*(.data .data.* .gnu.linkonce.d.*)
		*libm.a:*(.data .data.* .gnu.linkonce.d.*)
		*libgcc.a:*(.data .data.* .gnu.linkonce.d.*)
		*libz.a:*(.data .data.* .gnu.linkonce.d.*)
		*libaesnd.a:*(.data .data.* .gnu.linkonce.d.*)
		*libopengx.a:*(.data .data.* .gnu.linkonce.d.*)
		*libwiiuse.a:*(.data .data.* .gnu.linkonce.d.*)
		*libbte.a:*(.data .data.* .gnu.linkonce.d.*)
		*crtbegin*.o(.data .data.* .gnu.linkonce.d.*)
		*crtend*.o(.data .data.* .gnu.linkonce.d.*)
		*ecrti.o(.data .data.* .gnu.linkonce.d.*)
		*ecrtn.o(.data .data.* .gnu.linkonce.d.*)
		*(.data1)
		SORT(CONSTRUCTORS)
	} > mem1 :data = 0

	.sdata : ALIGN_WITH_INPUT {
		*(.sdata .sdata.* .gnu.linkonce.s.*)
		*(.lit8)
		*(.lit4)

		/* Ensure segment size is 32-byte aligned */
		. = ALIGN(32);
	} > mem1 :data = 0

	.sbss (NOLOAD) : {
		*(.dynsbss)
		*(.sbss .sbss.* .gnu.linkonce.sb.*)
		*(.scommon)
	} > mem1 :bss

	PROVIDE_HIDDEN( __sbss_start = ADDR(.sbss)                 );
	PROVIDE_HIDDEN( __sbss_end   = ADDR(.sbss) + SIZEOF(.sbss) );

	.bss (NOLOAD) : {
		*(.dynbss)
		*(.bss.wii_main_stack) /* pila principal (WiiMemory.c) */
		*CMakeFiles/soh.dir/src/*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*CMakeFiles/soh.dir/platform/wii/WiiGX.*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*CMakeFiles/soh.dir/platform/wii/WiiGraphics.*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*libultraship.a:*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*libogc.a:*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*libsysbase.a:*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*libc.a:*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*libm.a:*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*libgcc.a:*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*libz.a:*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*libaesnd.a:*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*libopengx.a:*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*libwiiuse.a:*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*libbte.a:*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*crtbegin*.o(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*crtend*.o(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*ecrti.o(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*ecrtn.o(.bss .bss.* .gnu.linkonce.b.* COMMON)

		/* Ensure segment size is 32-byte aligned */
		. = ALIGN(32);
	} > mem1 :bss

	PROVIDE_HIDDEN( __bss_start = ADDR(.bss)                );
	PROVIDE_HIDDEN( __bss_end   = ADDR(.bss) + SIZEOF(.bss) );

	PROVIDE_HIDDEN( __Arena1Lo = (__bss_end + 0x1f) &~ 0x1f );
	PROVIDE_HIDDEN( __Arena1Hi = 0x81800000                 );

	/* ================================================================== */
	/*   MEM2: todo lo que no se quedo en MEM1                             */
	/* ================================================================== */

	.text2 : {
		*(.text .text.* .gnu.linkonce.t.*)
		. = ALIGN(32);
	} > mem2 :text2 = 0

	/* Las tablas de excepciones solo se leen cuando se lanza una excepcion */
	.eh_frame_hdr : ALIGN(32) {
		*(.eh_frame_hdr)
		*(.eh_frame_entry .eh_frame_entry.*)
	} > mem2 :data2

	.eh_frame : ALIGN(4) {
		KEEP( *(.eh_frame) )
		*(.eh_frame.*)
	} > mem2 :data2

	.gcc_except_table : ALIGN(4) {
		*(.gcc_except_table .gcc_except_table.*)
	} > mem2 :data2

	.gnu_extab : ALIGN(4) {
		*(.gnu_extab*)
	} > mem2 :data2

	.rodata2 : ALIGN(32) {
		*(.rodata .rodata.* .gnu.linkonce.r.*)
	} > mem2 :data2

	.data2 : ALIGN(32) {
		*(.data .data.* .gnu.linkonce.d.*)
		. = ALIGN(32);
	} > mem2 :data2

	.bss2 (NOLOAD) : ALIGN(32) {
		*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		. = ALIGN(32);
	} > mem2 :bss2

	/* El heap en MEM2 empieza aqui (ver WiiMemory.c) */
	PROVIDE_HIDDEN( __mem2_end = ADDR(.bss2) + SIZEOF(.bss2) );

	/* ====================== */
	/*   Debugging metadata   */
	/* ====================== */

	/* Stabs debugging sections.  */
	.stab           0 : { *(.stab) }
	.stabstr        0 : { *(.stabstr) }
	.stab.excl      0 : { *(.stab.excl) }
	.stab.exclstr   0 : { *(.stab.exclstr) }
	.stab.index     0 : { *(.stab.index) }
	.stab.indexstr  0 : { *(.stab.indexstr) }
	.comment 0 (INFO) : { *(.comment); LINKER_VERSION; }
	.gnu.build.attributes : { *(.gnu.build.attributes .gnu.build.attributes.*) }

	/* DWARF debug sections.
	   Symbols in the DWARF debugging sections are relative to the beginning
	   of the section so we begin them at 0. */
	/* DWARF 1 */
	.debug          0 : { *(.debug) }
	.line           0 : { *(.line) }
	/* GNU DWARF 1 extensions */
	.debug_srcinfo  0 : { *(.debug_srcinfo) }
	.debug_sfnames  0 : { *(.debug_sfnames) }
	/* DWARF 1.1 and DWARF 2 */
	.debug_aranges  0 : { *(.debug_aranges) }
	.debug_pubnames 0 : { *(.debug_pubnames) }
	/* DWARF 2 */
	.debug_info     0 : { *(.debug_info .gnu.linkonce.wi.*) }
	.debug_abbrev   0 : { *(.debug_abbrev) }
	.debug_line     0 : { *(.debug_line .debug_line.* .debug_line_end) }
	.debug_frame    0 : { *(.debug_frame) }
	.debug_str      0 : { *(.debug_str) }
	.debug_loc      0 : { *(.debug_loc) }
	.debug_macinfo  0 : { *(.debug_macinfo) }
	/* SGI/MIPS DWARF 2 extensions */
	.debug_weaknames 0 : { *(.debug_weaknames) }
	.debug_funcnames 0 : { *(.debug_funcnames) }
	.debug_typenames 0 : { *(.debug_typenames) }
	.debug_varnames  0 : { *(.debug_varnames) }
	/* DWARF 3 */
	.debug_pubtypes 0 : { *(.debug_pubtypes) }
	.debug_ranges   0 : { *(.debug_ranges) }
	/* DWARF Extension.  */
	.debug_macro    0 : { *(.debug_macro) }
	.debug_addr     0 : { *(.debug_addr) }
	/* DWARF 5.  */
	.debug_line_str 0 : { *(.debug_line_str) }
	.debug_loclists 0 : { *(.debug_loclists) }
	.debug_names    0 : { *(.debug_names) }
	.debug_rnglists 0 : { *(.debug_rnglists) }
	.debug_str_offsets 0 : { *(.debug_str_offsets) }
	.debug_sup      0 : { *(.debug_sup) }

	/DISCARD/ : { *(.note.GNU-stack) *(.gnu_debuglink) *(.gnu.lto_*) }

}

ASSERT( ADDR(.sdata) + SIZEOF(.sdata) <= __boot_base,
        "Wii: no cabe: lo que se carga en MEM1 llega hasta donde va boot.dol (quitar cosas de la lista de MEM1 en soh-wii.ld)" )
/* Se deja al menos 1 MB de MEM1 libre para las bibliotecas de la consola */
ASSERT( __bss_end <= 0x81700000,
        "Wii: no cabe en MEM1: quedan menos de 1 MB libres (quitar cosas de la lista de MEM1 en soh-wii.ld)" )
