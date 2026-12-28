// hub.sv - the mapper hub of Sonic2011_32X_SDFX's core: krikzz's map_ssf/hub.sv (MIT, krikzz/mega-ed-pub) with
// map_sonicfx (the SSF mapper + the sound core + the special stages' floor engine) in the SSF mapper's place.

`include "../lib_base/defs.sv"

module map_hub(

	input  MapIn mai,
	output MapOut mout
);

	assign mout =
	mai.cfg.map_idx == `MAP_SSF ? mout_ssf :
										   mout_nom;

	MapOut mout_nom;
	map_nom nom_inst(mai, mout_nom);

	MapOut mout_ssf;
	map_sonicfx ssf_inst(mai, mout_ssf);

endmodule
