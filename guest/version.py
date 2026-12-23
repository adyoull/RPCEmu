"""Build the EtherRPCEm help string from the upstream VersionNum fields."""
from pathlib import Path
values=dict(line.split(None,1) for line in Path("guest/EtherVersion.txt").read_text().splitlines()
            if line.startswith("Module_"))
s='help:\n\t.string\t"EtherRPCEm\\t%s (%s) \\251 John Ballance/Castle, Alex Waugh, Andy Timmins"\n\t.align\n'
Path("build/version.inc").write_text(s%(values["Module_MajorVersion"],values["Module_Date"]))
