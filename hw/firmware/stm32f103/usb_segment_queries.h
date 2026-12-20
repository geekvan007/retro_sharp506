/* Compact indexed queries fit one 63-byte CDC line including CRLF. */
static void digits(uint32_t n,unsigned width) {
    while (width && used<sizeof(response)-1)
        response[used++]="0123456789ABCDEF"[(n>>(4*--width))&15];
}
static bool diag_query(const char *s) {
    if (equal(s,"USBV")) {
        append("PB5="); number(diag.pb5,1); append(" BOOT="); number(diag.first,1);
        append(" H="); number(diag.rise,1); append(" L="); number(diag.fall,1);
        append(" OFF="); number(diag.last_off,1); append(" MAX="); number(diag.max_off,1);
    } else if (equal(s,"USBX")) {
        append("V="); number(diag.nv,1); append(" S="); number(diag.ns,1);
        append(" Q="); number(diag.nq,1); append(" LOST="); number(diag.lost,1);
        append(" MS="); number(ticks,1);
    } else {
        if (s[0]!='U' || !s[1]) return false;
        int i=decimal(s+2);
        if (i<0) return false;
        if (s[1]=='V' && i<diag.nv) {
            const power_mark_t *p=&diag.event[i];
            append("V"); digits(i,2); append(" "); digits(p->time,8);
            append(" "); response[used++]=p->code; digits(p->pb5,1);
            append(" A"); digits(p->attempt,2); append(" S"); digits(p->segment,2);
        } else if (s[1]=='S' && i<diag.ns) {
            const bus_part_t *p=&diag.part[i];
            append("S"); digits(i,2); append(" "); digits(p->start,8); append(" "); digits(p->end,8);
            append(" A"); digits(p->attempt,2); append(" D"); digits(p->addr,2);
            append(" F"); digits(p->flags,2); append(" "); response[used++]=p->reason?p->reason:'_';
            append(" Q"); digits(p->first,3); append("+"); digits(p->count,3);
        } else if (s[1]=='Q' && i<diag.nq) {
            append("Q"); digits(i,3);
            for (int j=i;j<i+2 && j<diag.nq;j++) {
                const setup_meta_t *q=&diag.req[j];
                append(" "); digits(q->delta,4); digits(q->request,4); digits(q->value,4);
                digits(q->index,4); digits(q->length,4); digits(q->tx,4); digits(q->flags,2);
            }
        } else return false;
    }
    return true;
}
