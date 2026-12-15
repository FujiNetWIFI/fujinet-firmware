# SNDETECT: z88dk's SpectraNet test in BASIC. With border 5, port 033Bh's low three bits
# read 5 only where SpectraNet's CPLD snoops the border: the card in SpectraNet mode.
10 OUT 254,5
20 LET reg=IN 827
30 LET low=reg-8*INT (reg/8)
40 OUT 254,7
50 IF low=5 THEN PRINT "SNDETECT SPECTRANET": STOP
60 PRINT "SNDETECT NONE ";reg
