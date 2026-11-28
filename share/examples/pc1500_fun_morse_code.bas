1 REM MORSE CODE: TYPE A WORD TO SEE AND HEAR IT IN MORSE
10 DIM M$(26):FOR I=1 TO 26:READ M$(I):NEXT I
20 DATA ".-","-...","-.-.","-..",".","..-.","--.","....","..",".---","-.-"
30 DATA ".-..","--","-.","---",".--.","--.-",".-.","...","-","..-","...-"
35 DATA ".--","-..-","-.--","--.."
40 WAIT 64:INPUT "WORD? ";W$:WAIT 0
50 FOR I=1 TO LEN W$:C$=MID$(W$,I,1):K=ASC C$-64:IF K<1 OR K>26 THEN 90
60 CLS:PRINT C$;"  ";M$(K)
70 FOR J=1 TO LEN M$(K):D=1+2*(MID$(M$(K),J,1)="-"):BEEP 1,40,60*D:NEXT J
80 FOR J=1 TO 8:NEXT J
90 NEXT I:GOTO 40
