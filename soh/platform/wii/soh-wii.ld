/*
 * Linker script de SoH para Wii: reparte el programa entre las dos memorias.
 *
 *   MEM1 (0x80000000, 24 MB, rapida): el juego, el motor y todo lo que no este
 *                                     en la lista de abajo
 *   MEM2 (0x90000000, 64 MB, mas lenta): lo que casi no se ejecuta durante la
 *                                        partida y las tablas de excepciones
 *
 * El reparto se hace por archivo. Para mover algo a MEM2 hay que agregar su
 * patron en las cuatro secciones .text2, .rodata2, .data2 y .bss2. Los datos
 * pequenos (.sdata, .sbss, .sdata2) siempre se quedan en MEM1.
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
/* boot.dol deja aqui los datos comprimidos: el programa en MEM2 debe terminar antes */
__boot_mem2_buffer = 0x92800000;

MEMORY {
	mem1 (rwx) : ORIGIN = 0x80003f00, LENGTH = 0x81800000 - 0x80003f00
	mem2 (rwx) : ORIGIN = 0x90002000, LENGTH = 0x92800000 - 0x90002000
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
	/*   MEM2. Va primero: la primera regla que coincide se queda con la   */
	/*   seccion de entrada                                                */
	/* ================================================================== */

	.text2 : {
		*soh/Enhancements/randomizer/*(.text .text.* .gnu.linkonce.t.*)
		*soh/Enhancements/debugger/*(.text .text.* .gnu.linkonce.t.*)
		*soh/SohGui/*(.text .text.* .gnu.linkonce.t.*)
		*soh/Network/*(.text .text.* .gnu.linkonce.t.*)
		*libImGui.a:*(.text .text.* .gnu.linkonce.t.*)
		*libspdlog.a:*(.text .text.* .gnu.linkonce.t.*)
		*libprism.a:*(.text .text.* .gnu.linkonce.t.*)
		. = ALIGN(32);
	} > mem2 :text2 = 0

	.rodata2 : ALIGN(32) {
		*soh/Enhancements/randomizer/*(.rodata .rodata.* .gnu.linkonce.r.*)
		*soh/Enhancements/debugger/*(.rodata .rodata.* .gnu.linkonce.r.*)
		*soh/SohGui/*(.rodata .rodata.* .gnu.linkonce.r.*)
		*soh/Network/*(.rodata .rodata.* .gnu.linkonce.r.*)
		*libImGui.a:*(.rodata .rodata.* .gnu.linkonce.r.*)
		*libspdlog.a:*(.rodata .rodata.* .gnu.linkonce.r.*)
		*libprism.a:*(.rodata .rodata.* .gnu.linkonce.r.*)
	} > mem2 :data2

	/* Las tablas de excepciones solo se leen cuando se lanza una excepcion */
	.eh_frame_hdr : ALIGN(4) {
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

	.data2 : ALIGN(32) {
		*soh/Enhancements/randomizer/*(.data .data.* .gnu.linkonce.d.*)
		*soh/Enhancements/debugger/*(.data .data.* .gnu.linkonce.d.*)
		*soh/SohGui/*(.data .data.* .gnu.linkonce.d.*)
		*soh/Network/*(.data .data.* .gnu.linkonce.d.*)
		*libImGui.a:*(.data .data.* .gnu.linkonce.d.*)
		*libspdlog.a:*(.data .data.* .gnu.linkonce.d.*)
		*libprism.a:*(.data .data.* .gnu.linkonce.d.*)
		. = ALIGN(32);
	} > mem2 :data2

	.bss2 (NOLOAD) : ALIGN(32) {
		*soh/Enhancements/randomizer/*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*soh/Enhancements/debugger/*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*soh/SohGui/*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*soh/Network/*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*libImGui.a:*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*libspdlog.a:*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		*libprism.a:*(.bss .bss.* .gnu.linkonce.b.* COMMON)
		. = ALIGN(32);
	} > mem2 :bss2

	/* El heap en MEM2 empieza aqui (ver WiiMemory.c) */
	PROVIDE_HIDDEN( __mem2_end = ADDR(.bss2) + SIZEOF(.bss2) );

	/* ================================================================== */
	/*   MEM1                                                              */
	/* ================================================================== */

	.init : {
		*(.crt0 .crt0.*)
	} > mem1 :text = 0

	/* Code */
	.text : ALIGN_WITH_INPUT {
		KEEP( *(SORT_NONE(.init)) )
		*(.text.unlikely .text.*_unlikely .text.unlikely.*)
		*(.text.exit .text.exit.*)
		*(.text.startup .text.startup.*)
		*(.text.hot .text.hot.*)
		*(SORT(.text.sorted.*))
		*(.text .iplt .stub .text.* .gnu.linkonce.t.*)
		KEEP( *(SORT_NONE(.fini)) )

		/* Ensure segment size is 32-byte aligned */
		. = ALIGN(32);
	} > mem1 :text = 0

	/* Read-only data */
	.rodata : {
		KEEP( *(.rodata.__sys_versioninfo) )

		*(.rodata .rodata.* .gnu.linkonce.r.*)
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
		*(.data .data.* .gnu.linkonce.d.*)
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
		*(.bss .bss.* .gnu.linkonce.b.*)
		*(COMMON)

		/* Ensure segment size is 32-byte aligned */
		. = ALIGN(32);
	} > mem1 :bss

	PROVIDE_HIDDEN( __bss_start = ADDR(.bss)                );
	PROVIDE_HIDDEN( __bss_end   = ADDR(.bss) + SIZEOF(.bss) );

	PROVIDE_HIDDEN( __Arena1Lo = (__bss_end + 0x1f) &~ 0x1f );
	PROVIDE_HIDDEN( __Arena1Hi = 0x81800000                 );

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
        "Wii: no cabe: lo que se carga en MEM1 llega hasta donde va boot.dol (mover mas cosas a MEM2 en soh-wii.ld)" )
/* Se deja al menos 1 MB de MEM1 libre para las bibliotecas de la consola */
ASSERT( __bss_end <= 0x81700000,
        "Wii: no cabe en MEM1: quedan menos de 1 MB libres (mover mas cosas a MEM2 en soh-wii.ld)" )
