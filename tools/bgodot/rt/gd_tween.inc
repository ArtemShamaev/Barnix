/* Tween methods (included into gd_engine.c) */
static int tween_method(Obj *o, u32 name, Var *args, int argc, Var *r)
{
    TweenData *td = o->nat;
    if (!td) return 0;
    *r = v_obj(o);
    #define NEWITEM() do { if (td->n == td->cap) { int nc = td->cap ? td->cap * 2 : 8; TweenItem *x = gd_alloc(nc * sizeof(TweenItem)); if (td->it) { memcpy(x, td->it, td->n * sizeof(TweenItem)); gd_free(td->it); } td->it = x; td->cap = nc; } } while (0)
    switch (name) {
    case N_tween_property: {
        NEWITEM();
        TweenItem *it = &td->it[td->n++]; memset(it, 0, sizeof *it);
        it->kind = 1; it->obj = v_dup(args[0]);
        const char *pn = v_cstr(&args[1]); const char *colon = pn; while (*colon && *colon != ':') colon++;
        it->comp = -1;
        if (*colon) { char nm[64]; u32 l = (u32)(colon - pn); if (l > 63) l = 63; memcpy(nm, pn, l); nm[l] = 0; it->prop = intern(nm); char c = colon[1]; it->comp = c == 'x' || c == 'r' ? 0 : c == 'y' || c == 'g' ? 1 : c == 'z' || c == 'b' ? 2 : 3; }
        else it->prop = intern(pn);
        it->to = v_dup(args[2]); it->dur = v_num(args[3]); it->trans = td->trans; it->ease = td->ease;
        it->par = td->parallel && td->n > 1; if (td->next_par) { it->par = td->n > 1; td->next_par = 0; }
        return 1; }
    case N_tween_callback: { NEWITEM(); TweenItem *it = &td->it[td->n++]; memset(it, 0, sizeof *it); it->kind = 2; it->cb = v_dup(args[0]); it->par = td->parallel && td->n > 1; return 1; }
    case N_tween_interval: { NEWITEM(); TweenItem *it = &td->it[td->n++]; memset(it, 0, sizeof *it); it->kind = 3; it->dur = v_num(args[0]); it->par = td->parallel && td->n > 1; return 1; }
    case N_set_parallel: td->parallel = argc ? v_truthy(args[0]) : 1; return 1;
    case N_parallel: td->next_par = 1; return 1;
    case N_chain: td->parallel = 0; return 1;
    case N_set_trans: td->trans = (int)v_toint(args[0]); if (td->n) td->it[td->n - 1].trans = td->trans; return 1;
    case N_set_ease: td->ease = (int)v_toint(args[0]); if (td->n) td->it[td->n - 1].ease = td->ease; return 1;
    case N_kill: td->killed = 1; *r = V_NIL; return 1;
    case N_is_running: *r = v_bool(!td->killed && !td->done); return 1;
    case N_is_valid: *r = v_bool(!td->killed && !td->done); return 1;
    case N_set_loops: case N_bind_node: case N_set_process_mode: case N_pause: case N_play: return 1;
    }
    #undef NEWITEM
    *r = V_NIL;
    return 0;
}
