: [CHAR] CHAR LIT-COMPILE ; IMMEDIATE
: (
  1 BEGIN
    KEY DUP 0= IF 2DROP EXIT THEN
    DUP [CHAR] ( =
    IF DROP 1+
    ELSE [CHAR] ) = IF 1- THEN THEN
  DUP 0= UNTIL
  DROP
  ; IMMEDIATE

(
  Now we have multi-line comments!
  This algorithm pushes 1 to the stack (the opening bracket) and then consumes
  characters from the input buffer via KEY repeatedly. Each left bracket
  increments the counter by 1 and each right bracket decrements by 1. When the
  counter hits zero, the loop breaks, allowing for nested brackets (like in this
  comment!)
)

: \ 0XA PARSE 2DROP ; IMMEDIATE

: ? ( addr -- ) @ . ;
: C? ( addr -- ) C@ . ;
: CELLS ( n -- n_c ) CELL * ;

\ Variable and array creation
: VARIABLE! CREATE , ;
: VARIABLE CREATE 0 , ;
: FVARIABLE! CREATE F, ;
: FVARAIBLE CREATE 0.0 F, ;
: CONSTANT CREATE , DOES> @ ;
: 2CONSTANT ( x1 x2 "name" -- ) ( name: -- x1 x2 )
  CREATE , , DOES> DUP CELL + @ SWAP @ ;
: FCONSTANT CREATE F, DOES> F@ ;
: ARRAY CREATE CELLS ALLOT DOES> SWAP CELLS + ;
: CARRAY CREATE ALLOT DOES> + ;

\ Add to an address
: +! ( n addr -- ) DUP @ ROT + SWAP ! ;

\ Constants for Boolean flags
0 CONSTANT F
-1 CONSTANT T

\ Parse the next token in the input stream
\ ( 0 0 ) means end of input
: NEXT-TOKEN ( -- a u )
  BEGIN
    PARSE-NAME DUP IF T ELSE
      2DROP REFILL 0= IF 0 0 T ELSE F THEN
    THEN
  UNTIL ;

\ Now we have line comments too!

: FORGETX DUP @ LATEST ! DP ! ;
: FORGETLAST LATEST @ FORGETX ;
: FORGET NEXT-TOKEN FIND IF FORGETX ELSE 2DROP THEN ;

\ Words for entering compile mode for immediate execution
\ State 0 = interpret, 1 = compile
: [ 0 STATE ! ; IMMEDIATE
: ] 1 STATE ! ;
: [: :NONAME ; IMMEDIATE
: ;] POSTPONE EXIT POSTPONE [ EXECUTE FORGETLAST ; IMMEDIATE

\ Cheap word for creating aliases
: ALIAS ( "newname" "oldname" -- ) CREATE ' , DOES> @ EXECUTE ;
ALIAS NB. \
ALIAS (R: ( IMMEDIATE

\ Run a word or compile it into the current definition based on STATE
: RUN-OR-COMPILE ( xt -- )
  STATE @ IF
    DUP IMMEDIATE? IF EXECUTE ELSE , THEN
  ELSE EXECUTE THEN ;

: RECURSE LATEST @ , ; IMMEDIATE

\ Words for manipulating array and carray pointers
: PTR++ ( a -- a++ ) DUP @ DUP CELL + ROT ! ;
: --PTR ( a -- --a ) DUP @ CELL - DUP ROT ! ;
: CPTR++ ( a -- a++ ) DUP @ DUP 1+ ROT ! ;
: --CPTR ( a -- --a ) DUP @ 1- DUP ROT ! ;

\ Print a string immediately
: ." POSTPONE S" STATE @ IF POSTPONE TYPE ELSE TYPE THEN ; IMMEDIATE

\ Some string printing utilities now
0X20 CONSTANT BL
: SPACE BL EMIT ;
: CR 0XA EMIT ;
\ Print n spaces
: SPACES ( n -- ) 0 ?DO SPACE LOOP ;

: ABS ( n -- |n| ) DUP 0< IF NEGATE THEN ;

: SQUARE ( n -- n^2 ) DUP * ;
: QUAD ( n -- n^4 ) SQUARE SQUARE ;

: FAC ( n -- n! )
  1 SWAP
  BEGIN DUP
  WHILE TUCK * SWAP 1-
  REPEAT DROP ;

: FIB ( n -- F_n )
  1 0 ROT    ( 1 0 n )
  BEGIN DUP  ( b a k k )
  WHILE      ( b a k )
    -ROT     ( k b a )
    SWAP     ( k a b )
    TUCK     ( k b a b )
    +        ( k b a+b )
    SWAP     ( k a+b b )
    ROT      ( a+b b k )
    1-       ( a+b b k-1 )
  REPEAT DROP NIP ( b ) ;

\ Floating-point constants
2.0 PI F* FCONSTANT TAU

\ Store a counted string in the dictionary
: STRING, ( addr u -- a )
  HERE -ROT            ( a addr u )
  BEGIN DUP WHILE
    OVER C@ C,
    1- SWAP 1+ SWAP
  REPEAT 2DROP ;

\ Counted strings: store a length byte then the string after
: CSTRING, ( addr u -- c-addr ) HERE -ROT DUP C, STRING, DROP ;

\ Look up a counted string in regular string format
: COUNT ( c-addr -- addr u )  DUP 1+ SWAP C@ ;

\ Type a counted string
: CTYPE ( c-addr -- ) COUNT TYPE ;

\ String equality
: S= ( a1 u1 a2 u2 -- ? )
  ROT OVER <> IF 3DROP F EXIT THEN  \ test lengths
  ( a1 a2 u )
  BEGIN DUP WHILE
    -ROT 2DUP C@ SWAP C@ <> IF 3DROP F EXIT THEN
    1+ SWAP 1+ ROT 1-
  REPEAT 3DROP T ;

\ Memory operations
: ERASE ( c-addr u -- ) 0 FILL ;
: BLANK ( c-addr u -- ) BL FILL ;
\ Copy u chars from c-addr1 to c-addr2, lowest address first
: CMOVE ( c-addr1 c-addr2 u -- )
  0 ?DO
    OVER I + C@
    OVER I + C!
  LOOP 2DROP ;
\ Copy u chars from c-addr1 to c-addr2, highest address first
: CMOVE> ( c-addr1 c-addr2 u -- )
  ?DUP IF
    0 SWAP 1- DO
    OVER I + C@
    OVER I + C!
    -1 +LOOP
  THEN 2DROP ;

\ Convenience to hide many things
: HIDES-DISPATCH ( addr len -- ? )
  2DUP S" ;HIDES" S= IF 2DROP   T EXIT THEN
  FIND               IF (HIDE)  F EXIT THEN
  ." ? " TYPE CR                F ;

: HIDES BEGIN PARSE-NAME HIDES-DISPATCH UNTIL ;
HIDE HIDES-DISPATCH

\ File handling
: BIN ( fam1 -- fam2 ) FAM_BIN OR ;
HIDE FAM_BIN

\ EXPR implementation
\ -------------------

(
  EXPR is a "bracketed" opt-in infix operator expression.

  The idea is that within the bounds of EXPR and ;EXPR, arithmetic will be
  evaluated using infix precedence levels. Words will push themselves to a
  level stack if their level is greater than or equal to than what is already
  on the stack. If their level is lower, they will evaluate what is there
  instead.

  EXPR can work in both modes.

  In interpret mode, we just need to either push operators to the level stack
  or evaluate them to the data stack as we go.

  In compile mode, the act of "evaluating" is actually compiling with , or F,.
  This is quite nice, since we just write to HERE and everything flows through
  nicely, as expected.

  Level words will be passed around as pairs at all points: the address (xt) and
  the level (L). Therefore the capacity of the level stack is half its number of
  cells, because each entry takes up two cells.
)

\ Allow us to use (L: to introduce comments
: (L: POSTPONE ( ; IMMEDIATE

\ Firstly, we need the level stack
32 ARRAY LSTACK
0 LSTACK CONSTANT LSP0
LSP0 VARIABLE! LSP

: LSP! LSP ! ;
: LSTACK-EMPTY? 0 LSTACK LSP @ >= ;
: LSP++ ( -- a ) LSP PTR++ ;
: --LSP ( -- a ) LSP --PTR ;
: >LSP ( a -- ) LSP++ ! ;
: LSP> ( -- a ) --LSP @ ;
: LPUSH ( xt L -- ) (L: -- xt L ) SWAP >LSP >LSP ;
: LPOP ( -- xt L ) (L: xt L -- ) LSP> LSP> SWAP ;
: L@ ( -- a ) (L: a -- a ) LSP @ CELL - @ ;

\ Now, we need somewhere to store the EXPR-specific operators: its own
\ dictionary, essentially. We do this with five parallel arrays for the address xt,
\ level L, name address a as a counted string, and whether the word is right-associative or not.
256 CONSTANT LDICT-SIZE
LDICT-SIZE  ARRAY LDICT-XT
LDICT-SIZE CARRAY LDICT-L
LDICT-SIZE  ARRAY LDICT-A
LDICT-SIZE  ARRAY LDICT-R?
VARIABLE LDICT-N

\ Store a new level word into the level dict
: (LEVEL) ( xt L r? addr u -- )
  CSTRING, ( xt L r? c-addr )
  LDICT-N @ ( xt L r? c-addr n )
  TUCK LDICT-A ! ( xt L r? n )
  TUCK LDICT-R? ! ( xt L n )
  TUCK LDICT-L C! ( xt n )
  TUCK LDICT-XT ! ( n )
  1+ LDICT-N ! ;

\ As above, but PARSE-NAME to get the next token instead of needing a string
: :LEVEL F PARSE-NAME (LEVEL) ;
: :RLEVEL T PARSE-NAME (LEVEL) ;

\ Find a level word in the level dict
: FIND-LEVEL ( addr u -- xt L r? true | addr u false )
  LDICT-N @ >R  \ stash the limit on the return stack
  0
  BEGIN DUP R@ < WHILE
    ( addr u i )
    \ stash i on the return stack to make dealing with the strings easier
    >R
    2DUP R@ LDICT-A @ COUNT  ( addr u addr u ai ui )
    S= IF                    ( addr u )
    2DROP R> DUP             ( i i )
    LDICT-XT @               ( i xt )
    SWAP DUP LDICT-L C@      ( xt i L )
    SWAP LDICT-R? @          ( xt L r? )
    R> DROP T EXIT           ( xt L r? true )
    THEN
    R> 1+
  REPEAT DROP R> DROP F ;  \ remove i and the limit, add false

\ Shunting-yard algorithm
\ Pop and execute everything on LSTACK with a >= level to the input
\ Then, push the input
\ We use some variables to store the pending level word while we work
\ This means the function is *not* re-entrant. Probably fine!
VARIABLE SHUNT-XT
VARIABLE SHUNT-L
VARIABLE SHUNT-R?
: (SHUNT) ( xt L r? -- )
  SHUNT-R? ! SHUNT-L ! SHUNT-XT !
  BEGIN
    LSTACK-EMPTY? IF F ELSE L@ SHUNT-L @ SHUNT-R? @ IF > ELSE >= THEN THEN
  WHILE
    LPOP DROP RUN-OR-COMPILE
  REPEAT
  SHUNT-XT @ SHUNT-L @ LPUSH ;

\ Sentinels for EXPR and [
0 CONSTANT SENTINEL-LEVEL
HERE CONSTANT EXPR-XT  1 ALLOT
HERE CONSTANT PAREN-XT 1 ALLOT

VARIABLE SEN-XT
VARIABLE EXPR-BAD

: SEN-EXPR ( sen -- )
  SEN-XT !
  BEGIN
    LSTACK-EMPTY? IF ." Unmatched close" CR T EXPR-BAD ! EXIT THEN
    ( xt L )
    LPOP
    \ if we've found the sentinel, we're done
    OVER SEN-XT @ = IF 2DROP EXIT THEN
    \ a different sentinel to sen: something wrong
    DUP SENTINEL-LEVEL = IF
      ." Mismatched bracket" CR T EXPR-BAD ! 2DROP EXIT
    THEN
    \ everything correct
    DROP RUN-OR-COMPILE
  AGAIN ;

: ;EXPR ( -- ) EXPR-XT SEN-EXPR ;
: ]EXPR ( -- ) PAREN-XT SEN-EXPR ;

: DISPATCH-TOKEN ( addr u -- terminate? )
  2DUP S" ;EXPR" S= IF 2DROP ;EXPR                          T EXIT THEN
  2DUP S" ["     S= IF 2DROP PAREN-XT SENTINEL-LEVEL LPUSH  F EXIT THEN
  2DUP S" ]"     S= IF 2DROP ]EXPR                          F EXIT THEN
  FIND-LEVEL IF     (SHUNT)                                 F EXIT THEN
  FIND       IF F 1 (SHUNT)                                 F EXIT THEN
  2DUP NUMBER? IF NIP NIP STATE @ IF LIT-COMPILE  THEN      F EXIT THEN
  2DUP REAL?   IF 2DROP   STATE @ IF FLIT-COMPILE THEN      F EXIT THEN
  ." ? " TYPE CR T EXPR-BAD !                               F ;

: EXPR ( -- )
  \ Set up: save entry LSP, set EXPR-BAD to F, and push the sentinel
  LSP @ >R
  F EXPR-BAD !
  EXPR-XT SENTINEL-LEVEL LPUSH
  \ Enter the EXPR interpreter
  BEGIN
    NEXT-TOKEN
    ( addr u )
    DUP 0= IF
      2DROP ." EXPR not terminated" CR
      T EXPR-BAD ! T
    ELSE
      EXPR-BAD @ IF
        2DUP S" ;EXPR" S= IF 2DROP T ELSE 2DROP F THEN
      ELSE
        DISPATCH-TOKEN
      THEN
    THEN
  UNTIL
  \ Restore RSP
  R> LSP!
  ; IMMEDIATE

' <  1 :LEVEL <
' <= 1 :LEVEL <=
' >  1 :LEVEL >
' >= 1 :LEVEL >=
' =  1 :LEVEL =
' <> 1 :LEVEL <>
' + 2 :LEVEL +
' - 2 :LEVEL -
' * 3 :LEVEL *
' / 3 :LEVEL /
' POW 4 :RLEVEL ^

' F<  1 :LEVEL F<
' F<= 1 :LEVEL F<=
' F>  1 :LEVEL F>
' F>= 1 :LEVEL F>=
' F=  1 :LEVEL F=
' F<> 1 :LEVEL F<>
' F+ 2 :LEVEL F+
' F- 2 :LEVEL F-
' F* 3 :LEVEL F*
' F/ 3 :LEVEL F/
' FPOW 4 :RLEVEL F^

\ We can now hide the internals
HIDES
  LSTACK LSP LSTACK-EMPTY? LSP++
  --LSP >LSP LSP> LPUSH
  LPOP L@ LDICT-SIZE LDICT-XT
  LDICT-L LDICT-A LDICT-N (LEVEL)
  SHUNT-XT SHUNT-L (SHUNT) DISPATCH-TOKEN
;HIDES


\ Outer interpreter
\ -----------------

(
  We can actually redefine our interpreter to run in Forth rather than C, and
  we will now do this because it makes expressing the control loop easier as well
  as simplifying error handling with access to words like ABORT directly. This is
  easier than in C since we're already inside the interpreter, rather than needing
  to rely on C helper functions or jumps.

  The interpreter loop here is very similar to EXPR above. We get the next token
  and then dispatch to try and find a word, parse a number, or parse a real. This
  also makes it nice to extend in future if we need to.

  INTERPRET-TOKEN is extracted to a separate word so we can take advantage of
  calling EXIT to early-return inside the word, which means the IF ladder doesn't
  need to be nested.

  It's easiest to bootstrap at the end since we depend on T/F (CONSTANT),
  comments, RUN-OR-COMPILE, EXPR (although ABORT could be redefined), ".,
  CR, etc.
)

: INTERPRET-TOKEN ( addr u -- )
  FIND IF RUN-OR-COMPILE                              EXIT THEN
  2DUP NUMBER? IF NIP NIP STATE @ IF LIT-COMPILE THEN EXIT THEN
  2DUP REAL? IF 2DROP STATE @ IF FLIT-COMPILE THEN    EXIT THEN
  ." ? " TYPE CR ;

: QUIT ( -- )
  \ Start by resetting the input stack, then resetting to
  \ interpret mode and clearing the return stack
  (RESET-INPUT)
  0 STATE !
  RSP0 RSP!
  BEGIN
    NEXT-TOKEN
    \ ( addr u ) on the stack: u=0 is the end of input so we use that for the condition
    DUP
    0= IF BYE THEN
    INTERPRET-TOKEN
  AGAIN ;

\ Now we need a way to unset everything on failure
\ End with QUIT to return to the main interpreter
: ABORT ( -- )
  DSP0 DSP!
  FSP0 FSP!
  F EXPR-BAD !
  LSP0 LSP!
  QUIT ;
HIDE EXPR-BAD

\ A few words that rely on these new mechanisms
\ Including source
: ?IO-ERROR ( c-addr u ior -- )
  ?DUP 0= IF 2DROP EXIT THEN
  -ROT TYPE ." : " .IOR CR ABORT ;

: INCLUDE-FILE ( fileid -- ) (INCLUDE-FILE) S" INCLUDE-FILE" ROT ?IO-ERROR ;
: INCLUDED ( c-addr u -- ) 2DUP (INCLUDED) ?IO-ERROR ;
: INCLUDE ( "name" -- ) PARSE-NAME INCLUDED ;

\ Finally, run it!
QUIT
