#define CONSTANT(cons)\
        dpush(cons);\
        NEXT();

#define BINOP(op)\
        b = dpop();\
        a = dpop();\
        dpush(a op b);\
        NEXT();

#define SBINOP(op)\
        sb = (scell)dpop();\
        sa = (scell)dpop();\
        dpush((cell)(sa op sb));\
        NEXT();

#define UCMPBINOP(op)\
        b = dpop();\
        a = dpop();\
        dpush(FBOOL(a op b));\
        NEXT();

#define SCMPBINOP(op)\
        sb = (scell)dpop();\
        sa = (scell)dpop();\
        dpush(FBOOL(sa op sb));\
        NEXT();

#define FBINOP(op)\
        fb = fpop();\
        fa = fpop();\
        fpush(fa op fb);\
        NEXT();

#define FCMPBINOP(op)\
        fb = fpop();\
        fa = fpop();\
        dpush(FBOOL(fa op fb));\
        NEXT();

#define FCONSTANT(cons)\
        fpush(cons);\
        NEXT();

#define WORD(e) do { if (!word(&tok, &tok_len, e)) goto xt_interpret; } while(0)
#define PTR_ALIGN() do { while ((uintptr_t)ptr % sizeof(cell)) ptr++; } while(0)

    // Interpreter
    // -----------
    do_halt:
        goto xt_interpret;
    do_execute:
        W = (cell *)dpop();
        goto *((word_t *)W)->code;
    do_state:
        dpush((cell)&state);
        NEXT();
    do_dp:
        dpush((cell)&here);
        NEXT();
    do_here:
        dpush((cell)here);
        NEXT();
    do_latest:
        dpush((cell)&latest);
        NEXT();
    do_bye:
        exit(EXIT_SUCCESS);
        // No NEXT(); because we just left the program
    do_us: {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
        dpush((scell)((cell)ts.tv_sec * 1000000u + (cell)ts.tv_nsec / 1000u));
        NEXT();
    }

    // Stacks
    // ------
    do_dsp0:
        dpush((cell)dstack);
        NEXT();
    do_dsp_store:
        dsp = (cell *)dpop();
        NEXT();
    do_rsp0:
        dpush((cell)rstack);
        NEXT();
    do_rsp_store:
        rsp = (cell *)dpop();
        NEXT();
    do_fsp0:
        dpush((cell)fstack);
        NEXT();
    do_fsp_store:
        fsp = (real *)dpop();
        NEXT();

    // Stack manipulation
    // ------------------
    // ( a -- )
    do_dot:
        sa = (scell)dpop();
        printf("%" PRIdPTR " ", sa);
        NEXT();
    // ( a -- )
    do_dot_x:
        a = dpop();
        printf("0X%" PRIXPTR " ", a);
        NEXT();
    // ( -- )
    do_print_stack:
        for (cell *p = dstack; p < dsp; p++) printf("%" PRIdPTR " ", (scell)*p);
        putc('\n', stdout);
        NEXT();
    // (R: a -- )
    do_r_dot:
        a = rpop();
        printf("%" PRIdPTR " ", sa);
        NEXT();
    // (R: a -- )
    do_r_dot_x:
        a = rpop();
        printf("0X%" PRIXPTR " ", sa);
        NEXT();
    do_print_rstack:
        for (cell *p = rstack; p < rsp; p++) printf("%" PRIdPTR " ", (scell)*p);
        putc('\n', stdout);
        NEXT();
    do_print_rstack_x:
        for (cell *p = rstack; p < rsp; p++) printf("0X%" PRIXPTR " ", (scell)*p);
        putc('\n', stdout);
        NEXT();
    // (F: a -- )
    do_fdot:
        fa = fpop();
        printf("%" PRIREAL "\n", fa);
        NEXT();
    // ( -- )
    do_print_fstack:
        for (real *p = fstack; p < fsp; p++) printf("%" PRIREAL "\n", *p);
        NEXT();
    // ( a -- a a )
    do_dup:
        *dsp = *(dsp - 1);
        dsp++;
        NEXT();
    // ( a -- )
    do_drop:
        dsp--;
        NEXT();
    // ( a b -- b a )
    do_swap:
        a = *(dsp - 2);
        *(dsp - 2) = *(dsp - 1);
        *(dsp - 1) = a;
        NEXT();
    // ( a b -- a b a )
    do_over:
        *dsp = *(dsp - 2);
        dsp++;
        NEXT();
    // ( a -- 0 | a a )
    do_qdup:
        if (*(dsp - 1) != 0) dpush(*(dsp - 1));
        NEXT();
    // ( a b -- a b a b )
    do_2dup:
        dpush(*(dsp - 2));
        dpush(*(dsp - 2));
        NEXT();
    // ( a b -- )
    do_2drop:
        dsp -= 2;
        NEXT();
    // ( a b c d -- c d a b )
    do_2swap:
        a = *(dsp - 4);
        b = *(dsp - 3);
        *(dsp - 4) = *(dsp - 2);
        *(dsp - 3) = *(dsp - 1);
        *(dsp - 2) = a;
        *(dsp - 1) = b;
        NEXT();
    // ( a b c -- )
    do_3drop:
        dsp -= 3;
        NEXT();
    // ( a b c -- b c a )
    do_rot:
        a = *(dsp - 3);
        *(dsp - 3) = *(dsp - 2);
        *(dsp - 2) = *(dsp  -1);
        *(dsp - 1) = a;
        NEXT();
    // ( a b c -- c a b )
    do_minus_rot:
        a = *(dsp - 3);
        *(dsp - 3) = *(dsp - 1);
        *(dsp - 1) = *(dsp - 2);
        *(dsp - 2) = a;
        NEXT();
    // ( a b -- b )
    do_nip:
        *(dsp - 2) = *(dsp - 1);
        dsp--;
        NEXT();
    // ( a b -- b a b )
    do_tuck:
        a = *(dsp - 2);
        *(dsp - 2) = *(dsp - 1);
        *(dsp - 1) = a;
        dpush(*(dsp - 2));
        NEXT();
    // ( a -- ) (R: -- a )
    do_to_rstack:
        rpush(dpop());
        NEXT();
    // ( -- a ) (R: a -- )
    do_from_rstack:
        dpush(rpop());
        NEXT();
    // ( -- a ) (R: a -- a)
    do_fetch_rstack:
        dpush(*(rsp - 1));
        NEXT();
    // ( a -- ) (F: -- a )
    do_to_fstack:
        fpush((real)(scell)dpop());
        NEXT();
    do_from_fstack:
    // ( -- a ) (F: a -- )
        dpush((cell)(scell)fpop());
        NEXT();
    // ( -- a )
    do_depth:
        dpush(dsp - dstack);
        NEXT();

    // Arithmetic
    // ----------
    do_plus: SBINOP(+)
    do_minus: SBINOP(-)
    do_mul: SBINOP(*)
    do_div: SBINOP(/)
    do_uplus: BINOP(+)
    do_uminus: BINOP(-)
    do_umul: BINOP(*)
    do_udiv: BINOP(/)
    do_pow:
        b = dpop();  // exp
        a = dpop();  // base
        aa = 1;      // result
        while (b) {
            if (b & 1)
                aa *= a;
            a *= a;
            b >>= 1;
        }
        dpush(aa);
        NEXT();
    do_mod: SBINOP(%)
    // ( n1 n2 -- rem quot )
    do_div_mod:
        b = dpop();
        a = dpop();
        dpush((cell)((scell)a % (scell)b));
        dpush((cell)((scell)a / (scell)b));
        NEXT();
    do_modpow:
        bb = dpop();  // mod
        b = dpop();   // exp
        a = dpop();   // base
        aa = 1;       // result
        a %= bb;
        while (b) {
            if (b & 1)
                aa = (aa * a) % bb;
            a = (a * a) % bb;
            b >>= 1;
        }
        dpush(aa);
        NEXT();
    do_lt: SCMPBINOP(<)
    do_lte: SCMPBINOP(<=)
    do_gt: SCMPBINOP(>)
    do_gte: SCMPBINOP(>=)
    do_eq: SCMPBINOP(==)
    do_neq: SCMPBINOP(!=)
    do_ult: UCMPBINOP(<)
    do_ulte: UCMPBINOP(<=)
    do_ugt: UCMPBINOP(>)
    do_ugte: UCMPBINOP(>=)
    // These are for efficiency - better as code words than colon owrds
    // ( n -- n+1 )
    do_1p:
        *(scell *)(dsp - 1) += 1;
        NEXT();
    // ( n -- n-1 )
    do_1m:
        *(scell *)(dsp - 1) -= 1;
        NEXT();
    // ( n -- n+1 )
    do_2p:
        *(scell *)(dsp - 1) += 2;
        NEXT();
    // ( n -- n-2 )
    do_2m:
        *(scell *)(dsp - 1) -= 2;
        NEXT();
    // ( n -- ? )
    do_0eq:
        *(dsp - 1) = *(dsp - 1) == 0;
        NEXT();
    // ( n -- ? )
    do_0neq:
        *(dsp - 1) = *(dsp - 1) != 0;
        NEXT();
    // ( n -- ? )
    do_is_pos:
        *(dsp - 1) = FBOOL(*(scell *)(dsp - 1) > 0);
        NEXT();
    // ( n -- ? )
    do_is_neg:
        *(dsp - 1) = FBOOL(*(scell *)(dsp - 1) < 0);
        NEXT();
    // ( n -- 2n )
    do_mul2:
        *(scell *)(dsp - 1) *= 2;
        NEXT();
    // ( n -- n/2 )
    do_div2:
        *(scell *)(dsp - 1) /= 2;
        NEXT();
    // ( n -- -n )
    do_negate:
        *(scell *)(dsp - 1) = 0 - *(scell *)(dsp - 1);
        NEXT();

    // Floating-point arithmetic
    // -------------------------
    do_fplus: FBINOP(+)
    do_fminus: FBINOP(-)
    do_fmul: FBINOP(*)
    do_fdiv: FBINOP(/)
    do_flt: FCMPBINOP(<)
    do_flte: FCMPBINOP(<=)
    do_fgt: FCMPBINOP(>)
    do_fgte: FCMPBINOP(>=)
    do_feq: FCMPBINOP(=)
    do_fneq: FCMPBINOP(!=)
    do_fpow:
        fb = fpop();
        fa = fpop();
        fpush((real)pow((double)fa, (double)fb));
        NEXT();

    // Floating-point constants
    // ------------------------
    do_1_pi: FCONSTANT(M_1_PI)
    do_2_pi: FCONSTANT(M_2_PI)
    do_2_sqrtpi: FCONSTANT(M_2_SQRTPI)
    do_e: FCONSTANT(M_E)
    do_pi: FCONSTANT(M_PI)
    do_ln2: FCONSTANT(M_LN2)
    do_ln10: FCONSTANT(M_LN10)
    do_log2e: FCONSTANT(M_LOG2E)
    do_log10e: FCONSTANT(M_LOG10E)
    do_pi_2: FCONSTANT(M_PI_2)
    do_pi_4: FCONSTANT(M_PI_4)
    do_sqrt1_2: FCONSTANT(M_SQRT1_2)
    do_sqrt2: FCONSTANT(M_SQRT2)

    // Bitwise combinators
    do_and: BINOP(&)
    do_or: BINOP(|)
    do_xor: BINOP(^)
    do_invert:
        dpush(~dpop());
        NEXT();
    do_lshift:
        *(dsp - 2) <<= *(dsp - 1);
        dsp--;
        NEXT();
    do_rshift:
        *(dsp - 2) >>= *(dsp - 1);
        dsp--;
        NEXT();
    do_popcnt:
        for (a = 0, b = dpop(); b; ++a)
            b &= b - 1;
        dpush(a);
        NEXT();

    // Strings
    // -------
    do_s_quo:
        parse('"', &a, &b);
        if (b > 0 && isspace(*(char *)a)) { a++; b--; }
        if (state == COMPILE) {
            // Compile the (S") word, then inline the data as a counted string
            comma((cell)w_s_quo_runtime);
            comma(b);
            memcpy(here, (char *)a, b);
            here += b;
            align();
        } else {
            // Copy into the string buffer and push addr/len
            dpush(string_pad_write((char *)a, b));
            dpush(b);
        }
        NEXT();
    do_s_quo_runtime:
        b = *IP++;
        dpush((cell)IP);
        dpush(b);
        // Align IP
        ptr =  (uint8_t *)IP + b;
        PTR_ALIGN();
        IP = (cell *)ptr;
        NEXT();
    do_hash_quo:
        parse('"', &a, &b);
        if (b > 0 && isspace(*(char *)a)) { a++; b--; }
        if (state == COMPILE) {
            comma((cell)w_lit);
            comma(b);
        } else {
            dpush(b);
        }
        NEXT();
    // ( c -- )
    do_emit:
        putchar((int)(unsigned char)dpop());
        NEXT();
    // ( addr length -- )
    do_type:
        a = dpop();
        b = dpop();
        printf("%.*s", (int)a, (char *)b);
        NEXT();
    // ( c-addr u char -- )
    do_fill:
        memset(*(char **)(dsp - 3), (int)*(dsp - 1), (size_t)*(dsp - 2));
        dsp -= 3;
        NEXT();
    // ( addr-1 addr-2 u -- )
    do_move:
        memmove(*(void **)(dsp - 2), *(void **)(dsp - 3), (size_t)*(dsp - 1));
        dsp -= 3;
        NEXT();

    // Word defining
    // -------------
    do_docol:
#ifdef VERBOSE
        fprintf(stderr, "docol for '%.*s': W=%p body=%p body[0]=%p\n",
                    ((word_t*)W)->length, ((word_t*)W)->name,
                    (void*)W, (void*)((word_t*)W)->body, (void*)((word_t*)W)->body[0]);
        fflush(stderr);
#endif
        rpush((cell)IP);
        IP = (cell *)(((word_t *)W)->body);
        NEXT();
    do_exit:
        IP = (cell *)rpop();
        NEXT();
    do_lit:
        dpush(*IP++);
        NEXT();
    do_lit_compile:
        comma((cell)w_lit);
        comma(dpop());
        NEXT();
    do_flit:
        ptr = (uint8_t *)IP;
        fa = *(real *)ptr;
        fpush(fa);
        ptr += sizeof(real);
        PTR_ALIGN();
        IP = (cell *)ptr;
        NEXT();
    do_flit_compile:
        comma((cell)w_flit);
        fcomma(fpop());
        NEXT();
    do_char:
        WORD(nullptr);
        dpush((cell)(unsigned char)tok[0]);
        NEXT();
    do_tick:
        WORD("Expected token after '\n");
        w = find(tok, tok_len);
        dpush((cell)w);
        NEXT();
    do_tick_immediate:
        WORD("Expcted token after [']\n");
        w = find(tok, tok_len);
        comma((cell)w_lit);
        comma((cell)w);
        NEXT();
    do_colon:
        WORD("Expected name after :\n");
        w = create_header(tok, tok_len, w_docol->code);
        w_set_hidden(w);
        state = COMPILE;
        NEXT();
    do_colon_noname:
        w = create_header("", 0, w_docol->code);
        w_set_hidden(w);
        state = COMPILE;
        dpush((cell)w);
        NEXT();
    do_semico:
        comma((cell)w_exit);
        w_clear_hidden(latest);
        #ifdef VERBOSE
        fprintf(stderr, "after ; for word '%.*s': body[0]=%p body[1]=%p body[2]=%p\n",
                    latest->length, latest->name,
                    (void*)latest->body[0], (void*)latest->body[1], (void*)latest->body[2]);
        fprintf(stderr, "  w_at=%p w_dot=%p w_exit=%p\n",
                (void*)find("@",1), (void*)find(".",1), (void*)w_exit);
        fflush(stderr);
        #endif
        state = INTERPRET;
        NEXT();
    do_create:
        WORD("Expected name after CREATE\n");

        create_header(tok, tok_len, &&do_create_runtime);
        NEXT();
    do_create_runtime:
        // Push the created address (default behaviour)
        dpush((cell)((word_t *)W)->body);
        if (((word_t *)W)->does_code) {
            rpush((cell)IP);
            IP = (cell *)((word_t *)W)->does_code;
        }
        NEXT();
    do_does:
        comma((cell)w_does_runtime);
        NEXT();
    do_does_runtime:
        // Patch latest's does_code to point at the code following this primitive
        // in the defining word. IP currently points just past us.
        latest->does_code = (code_t)IP;
        // Now return from the defining word, since the post-DOES> code shouldn't run
        // during the defining word's execution.
        IP = (cell *)rpop();
        NEXT();
    do_postpone:
        WORD("Expected name after POSTPONE\n");
        w = find(tok, tok_len);
        if (!w) { printf("? %.*s\n", tok_len, tok); NEXT(); }
        if (w_is_immediate(w)) {
            // compile a call to it now: it'll run when the enclosing word runs
            comma((cell)w);
        } else {
            // compile code that, when the enclosing word runs, compiles a call to w
            comma((cell)w_lit);
            comma((cell)w);
            comma((cell)w_comma);
        }
        NEXT();
    do_immediate:
        w_set_immediate(latest);
        NEXT();
    do_inline:
        w_set_inline(latest);
        NEXT();
    // ( xt -- ? )
    do_is_immediate:
        a = dpop();
        dpush(FBOOL(w_is_immediate((word_t *)a)));
        NEXT();
    do_is_inline:
        a = dpop();
        dpush(FBOOL(w_is_inline((word_t *)a)));
        NEXT();
    // ( xt -- )
    do_set_hidden:
        w = (word_t *)(dpop());
        w_set_hidden(w);
        NEXT();
    do_hide:
        WORD("Expected name after HIDE\n");
        w = find(tok, tok_len);
        if (!w) { printf("? %.*s\n", tok_len, tok); NEXT(); }
        w_set_hidden(w);
        NEXT();
    // ( addr len -- xt true | addr len false )
    do_find:
        b = *(dsp - 1);
        a = *(dsp - 2);
        w = find((char *)a, (uint8_t) b);
        if (w) {
            *(dsp - 2) = (cell)w;
            *(dsp - 1) = F_TRUE;
        } else {
            *dsp++ = F_FALSE;
        }
        NEXT();
    // ( -- )
    do_see:
        WORD("Expected name after SEE\n");
        w = find(tok, tok_len);
        if (!w) { printf("? %.*s\n", tok_len, tok); NEXT(); }

        printf(": %.*s", w->length, w->name);
        if (w->code != w_docol->code) {
            // Not a colon word: nothing threaded to walk.
            if (w->does_code)
                printf("  ( CREATE/DOES> word )");
            else
                printf("  ( primitive )");
            if (w_is_immediate(w))
                printf(" IMMEDIATE");
            if (w_is_inline(w))
                // this should be unreachable, but future-proofding
                printf(" INLINE");
            if (w_is_hidden(w))
                printf(" ( hidden )");
            printf("\n");
            NEXT();
        }

        // Walk the threaded body until EXIT.
        p = q = (cell *)w->body;
        while (*p != (cell)w_exit) {
            ww = (word_t *)*p++;
            if (!w) {
                printf(" <null>");
                continue;
            }
            printf(" %.*s", ww->length, ww->name);
            if (ww == w_lit)
                printf(" %" PRIdPTR, (scell)*p++);
            else if (ww == w_branch || ww == w_0branch || ww == w_loop_runtime || ww == w_plus_loop_runtime || ww == w_qdo_runtime)
                printf(" [%+ld]", (long)((cell *)*p++));
            else if (ww == w_s_quo_runtime) {
                a = *p++;
                printf(" \"%.*s\"", (int)a, (char *)p);
                ptr = (uint8_t *)p + a;
                PTR_ALIGN();
                p = (cell *)ptr;
            }
        }
        printf(" ;");
        if (w_is_immediate(w)) printf(" IMMEDIATE");
        if (w_is_inline(w)) printf(" INLINE");
        printf("\n");
        NEXT();
    do_words:
        w = latest;
        while (w) {
            printf("%.*s", w->length, w->name);
            if (w_is_immediate(w)) printf(" (IMMEDIATE)");
            if (w_is_hidden(w)) printf(" ( hidden )");
            printf("\n");
            w = w->link;
        }
        NEXT();

    // Memory
    // ------
    do_align:
        align();
        NEXT();
    do_comma:
        comma(*(dsp - 1));
        dsp--;
        NEXT();
    do_cell:
        *dsp = (cell)sizeof(cell);
        dsp++;
        NEXT();
    do_allot:
        allot(*(dsp - 1));
        dsp--;
        NEXT();
    do_fetch:
        *(dsp - 1) = *((cell *)*(dsp - 1));
        NEXT();
    do_store:
        *(cell *)*(dsp - 1) = *(dsp - 2);
        dsp -= 2;
        NEXT();
    do_char_comma:
        *here = (char)*(dsp - 1);
        here++;
        dsp--;
        NEXT();
    do_char_fetch:
        *(dsp - 1) = (cell)*((uint8_t *)*(dsp - 1));
        NEXT();
    do_char_store:
        *(uint8_t *)*(dsp - 1) = (char)*(dsp - 2);
        dsp -= 2;
        NEXT();
    // (F: a -- )
    do_f_comma:
        fcomma(*(fsp-- - 1));
        NEXT();
    // ( a -- ) (F: -- v )
    do_f_fetch:
        *(fsp++ - 1) = *(real *)(dsp-- - 1);
        NEXT();
    // ( a -- ) (F: v -- )
    do_f_store:
        *(dsp-- - 1) = *(fsp-- - 1);
        NEXT();

    // Control flow
    // ------------
    do_branch:
        // Modify IP by the value currently stored in it
        // Cast through a uint8_t because we need to manipulate the raw pointer value; not cell-sized
        IP = (cell *)((uint8_t *)IP + (cell)*IP);
        NEXT();
    do_0branch:
        // Only branch if dpop is zero
        if (dpop() == F_FALSE) goto do_branch;
        IP++;
        NEXT();
    do_if:
        // Store 0branch word, push here to stack, and then save placeholder branch target
        comma((cell)w_0branch);
        dpush((cell)here);
        comma(0);
        NEXT();
    do_then:
        // Retrieve the location of the data after 0branch from the stack, and then
        // patch that location with the difference between here and there
        a = dpop();
        *(cell *)a = (cell)here - a;
        NEXT();
    do_else:
        // Store new branch word and placeholder
        comma((cell)w_branch);
        b = (cell)here;
        comma(0);
        // Update previous IF to jump to here
        a = dpop();
        *(cell *)a = (cell)here - a;
        // Finally, push the new patch location
        dpush(b);
        NEXT();
    do_begin:
        // Push the location to branch to
        dpush((cell)here);
        NEXT();
    do_again:
        // Insert a branch to the stored location
        a = dpop();
        comma((cell)w_branch);
        comma(a - (cell)here);
        NEXT();
    do_until:
        a = dpop();
        comma((cell)w_0branch);
        comma(a - (cell)here);
        NEXT();
    do_while:
        comma((cell)w_0branch);
        dpush((cell)here);
        comma(0);
        NEXT();
    do_repeat:
        // While patch
        a = dpop();
        // Begin target
        b = dpop();
        comma((cell)w_branch);
        comma(b - (cell)here);
        *(cell *)a = (cell)here - a;
        NEXT();
    // ( limit start -- ) (R: -- limit index )
    do_do_runtime:
        a = dpop();  // start
        b = dpop();  // limit
        rpush(b);
        rpush(a);
        NEXT();
    // ( limit start -- ) (R: -- limit index | )
    do_qdo_runtime:
        a = dpop();  // start
        b = dpop();  // limit
        if (a == b) goto do_branch;  // nothing to do, branch past the loop
        rpush(b);
        rpush(a);
        IP++;  // skip the offset
        NEXT();
    // (R: limit index -- limit index+1 | )
    do_loop_runtime:
        // on match, branch
        if (++*(rsp - 1) != *(rsp - 2)) goto do_branch;
        rsp -= 2;  // drop limit and index
        IP++;  // skip branch offset
        NEXT();
    // ( n -- ) (R: limit index -- limit index+n | )
    do_plus_loop_runtime:
        a = *(rsp - 1) - *(rsp - 2);  // index - limit, before stepping
        b = dpop();  // step
        *(rsp - 1) += b;
        // Stop when (index - limit) changes sign while moving towards zero.
        // A sign change while moving away is just wraparound, so keep looping.
        if ((scell)(a ^ (a + b)) >= 0 || (scell)(a ^ b) >= 0) goto do_branch;
        rsp -= 2;  // drop limit and index
        IP++;  // skip branch offset
        NEXT();
    do_plus_loop:
        a = dpop();  // loop start
        comma((cell)w_plus_loop_runtime);
        comma(a - (cell)here);
        b = dpop();  // ?DO patch location, or 0 for DO
        if (b) *(cell *)b = (cell)here - b;
        NEXT();
    do_do:
        comma((cell)w_do_runtime);
        dpush(0);
        dpush((cell)here);  // patch location
        NEXT();
    do_qdo:
        comma((cell)w_qdo_runtime);
        dpush((cell)here);  // patch location
        comma(0);
        dpush((cell)here);  // loop start, after offset
        NEXT();
    do_loop:
        a = dpop();  // patch location
        comma((cell)w_loop_runtime);
        comma(a - (cell)here);  // compile offset
        b = dpop();
        if (b) *(cell *)b = (cell)here - b;
        NEXT();
    do_i:
        dpush(*(rsp - 1));
        NEXT();
    do_j:
        dpush(*(rsp - 3));
        NEXT();
    do_k:
        dpush(*(rsp - 5));
        NEXT();
    do_unloop:
        // Drop limit and index
        rsp -= 2;
        NEXT();

    // Parsing
    // -------
    // ( -- addr )
    do_base:
        dpush((cell)&base);
        NEXT();
    // ( -- ? )
    do_refill:
        dpush(refill());
        NEXT();
    // ( -- c )
    do_key:
        dpush(key());
        NEXT();
    // ( -- addr len )
    do_parse_name:
        if (parse_token(&tok, &tok_len) != F_TRUE) {
            dpush(0);
            dpush(0);
            NEXT();
        }
        dpush(string_pad_write(tok, (size_t)tok_len));
        dpush((cell)tok_len);
        NEXT();
    // ( delim -- addr len )
    do_parse:
        c = (char)dpop();
        parse(c, &a, &b);
        dpush(a);
        dpush(b);
        NEXT();
    // ( u1 c-addr1 n1 -- u2 c-addr2 n2 )
    // Single-cell accumulator, unlike the standard's double cell
    do_to_number:
        bb = dpop();  // n1
        b = dpop();   // c-addr1
        a = dpop();   // u1
        to_number(&a, &b, &bb, base);
        dpush(a);
        dpush(b);
        dpush(bb);
        NEXT();
    // ( addr len -- n true | false )
    do_parse_number:
        tok = (char *)*(dsp - 2);
        tok_len = (uint8_t)*(dsp - 1);
        b = parse_number(tok, tok_len, &sa);
        if (b) {
            *(dsp - 2) = (cell)sa;
            *(dsp - 1) = F_TRUE;
        } else {
            *(dsp - 2) = F_FALSE;
            dsp--;
        }
        NEXT();
    // ( addr len -- true | false ) (F: -- n | )
    do_parse_real:
        tok = (char *)*(dsp - 2);
        tok_len = (uint8_t)*(dsp - 1);
        b = parse_real(tok, tok_len, &fa);
        dsp--;
        *(dsp - 1) = b;
        if (b)
            *fsp++ = fa;
        NEXT();

    // Files
    // -----
    // Files access modes, all ( -- fam )
    do_fam_ro: CONSTANT(FAM_READ)
    do_fam_wo: CONSTANT(FAM_WRITE)
    do_fam_rw: CONSTANT(FAM_READ | FAM_WRITE)
    do_fam_bin: CONSTANT(FAM_BIN)
    // Constant streams, all ( -- fileid )
    do_stdin: CONSTANT(file_pad_index_to_handle(0))
    do_stdout: CONSTANT(file_pad_index_to_handle(1))
    do_stderr: CONSTANT(file_pad_index_to_handle(2))
    // Error printing, ( ior -- )
    do_dot_ior:
        a = dpop();
        // We use stdout here because most forth printing is done to stdout currently
        fputs(strerror((int)a), stdout);
        NEXT();
    // ( c-addr u fam -- fileid ior )
    do_open_file:
        a = dpop();  // fam
        bb = dpop();  // u
        b = dpop();  // c-addr
        a = forth_open_file((char *)b, bb, a, FO_USER, &aa);
        dpush(aa);
        dpush(a);
        NEXT();
    // ( fileid -- ior )
    do_close_file:
        dpush(file_pad_close(dpop(), FO_USER));
        NEXT();
    // ( c-addr u1 fileid -- u2 ior )
    do_read_file:
        a = dpop();  // fileid
        bb = dpop();  // u1
        b = dpop();  // c-addr
        a = file_pad_read_file((char *)b, bb, a, &aa);
        dpush(aa);
        dpush(a);
        NEXT();
    // ( c-addr u1 fileid -- u2 success? ior )
    do_read_line:
        a = dpop();  // fileid
        bb = dpop();  // u1
        b = dpop();  // c-addr
        a = file_pad_read_line((char *)b, bb, a, &bb, &aa);
        dpush(aa);
        dpush(bb);
        dpush(a);
        NEXT();
    // ( fileid -- len ior )
    do_file_size:
        a = dpop();  // fileid
        a = file_pad_file_size(a, &aa);
        dpush(aa);
        dpush(a);
        NEXT();
    // ( fileid -- len ior )
    do_file_position:
        a = dpop();  // fileid
        a = file_pad_file_position(a, &aa);
        dpush(aa);
        dpush(a);
        NEXT();
    // ( pos fileid -- ior )
    do_file_reposition:
        a = dpop();  // fileid
        aa = dpop();  // pos
        dpush(file_pad_file_reposition(a, aa));
        NEXT();
    // ( -- )
    do_reset_input:
        reset_input_sources();
        NEXT();
    // ( fileid -- ior )
    do_include_file:
        dpush(push_file_input(dpop()));
        NEXT();
    // ( c-addr u -- ior )
    do_included:
        b = dpop();
        a = dpop();
        dpush(include_named((const char *)a, b));
        NEXT();
