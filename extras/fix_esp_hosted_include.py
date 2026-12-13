Import("env")

for var in ("CCFLAGS", "CFLAGS", "CXXFLAGS"):
    flags = env.get(var, [])
    if "-include" in flags and "eh_host_port_master_config.h" in flags:
        new_flags = []
        skip_inc = True
        skip_hdr = True
        for f in flags:
            if f == "-include" and skip_inc:
                skip_inc = False
                continue
            if f == "eh_host_port_master_config.h" and skip_hdr:
                skip_hdr = False
                new_flags.append("-includeeh_host_port_master_config.h")
                continue
            new_flags.append(f)
        env.Replace(**{var: new_flags})
