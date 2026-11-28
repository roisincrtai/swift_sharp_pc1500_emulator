1 REM MORSE BEEP: SHOWS AND SOUNDS A WORD IN INTERNATIONAL MORSE CODE
10 WAIT 0:DIM M$(25)*4
20 FOR K=0 TO 25:READ M$(K):NEXT K
30 WAIT 96:INPUT "WORD? ";W$:WAIT 0
40 FOR I=1 TO LEN W$:C=ASC MID$(W$,I,1)-65
50 IF C<0 OR C>25 THEN 90
60 CLS:PRINT MID$(W$,I,1);"  ";M$(C)
70 FOR J=1 TO LEN M$(C):IF MID$(M$(C),J,1)="." BEEP 1,40,60
75 IF MID$(M$(C),J,1)="-" BEEP 1,40,180
80 NEXT J:FOR J=1 TO 15:NEXT J
90 NEXT I:WAIT 64:PRINT "SENT ";W$:GOTO 30
100 DATA ".-","-...","-.-.","-..",".","..-.","--.","....","..",".---"
110 DATA "-.-",".-..","--","-.","---",".--.","--.-",".-.","...","-"
120 DATA "..-","...-",".--","-..-","-.--","--.."
