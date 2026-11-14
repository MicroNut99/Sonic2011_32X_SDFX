// krikzz's mega-ed-pub fpga/mapper/map_ssf/hub.sv (MIT), the SSF mapper replaced by map_scdss (Sonic CD 2011
// CD32X: map_ssf unchanged inside it, with the special stages' floor engine beside it). Nothing else changed.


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
	map_scdss ssf_inst(mai, mout_ssf);	// Sonic CD 2011 CD32X: map_ssf with the floor engine beside it (map_scdss.sv)



endmodule
