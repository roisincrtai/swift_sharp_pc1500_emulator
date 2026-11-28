1 REM MORSE CODE: TRANSLATES A MESSAGE INTO MORSE, PRINTS IT AND BEEPS IT
10 WAIT 0:DIM M$(35)*5:FOR I=0 TO 35:READ M$(I):NEXT I
20 INPUT "MESSAGE? ";T$
30 CSIZE 2:COLOR 1:LPRINT "MORSE CODE":LF 1
40 FOR I=1 TO LEN T$:C$=MID$(T$,I,1):A=ASC C$:K=-1
50 IF A>=65 AND A<=90 LET K=A-65
60 IF A>=48 AND A<=57 LET K=A-22
70 IF K<0 COLOR 2:LPRINT TAB 4;"/":GOTO 120
80 COLOR 3:LPRINT C$;:COLOR 0:LPRINT TAB 4;M$(K):PRINT C$;" ";M$(K)
90 FOR J=1 TO LEN M$(K):D=20:IF MID$(M$(K),J,1)="-" LET D=60
100 BEEP 1,80,D:NEXT J
120 NEXT I:CSIZE 1:COLOR 1:LF 1:LPRINT "MESSAGE: ";T$:COLOR 0:LF 3:END
200 DATA ".-","-...","-.-.","-..",".","..-.","--.","....","..",".---"
210 DATA "-.-",".-..","--","-.","---",".--.","--.-",".-.","...","-"
220 DATA "..-","...-",".--","-..-","-.--","--..","-----",".----"
230 DATA "..---","...--","....-",".....","-....","--...","---..","----."
