#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "vm.h"
int main(void){
  const char *s="HELLO"; int i;
  v3_str_op(5,32,0,0);
  for(i=0;s[i];i++) v3_str_op(3,32,i,s[i]);
  assert(!strcmp(v3_str(32,0),"HELLO"));
  assert(v3_str_op(6,32,0,0)==40);
  assert(v3_str_op(4,32,1,0)=='E');
  v3_str_op(2,9,32,0); assert(!strcmp(v3_str(9,0),"HELLO"));
  v3_str_op(3,9,0,'J'); assert(!strcmp(v3_str(9,0),"JELLO")&&!strcmp(v3_str(32,0),"HELLO"));
  assert(v3_str_op(6,77,0,0)==0 && v3_str_op(4,77,3,0)==0);
  for(i=1;i<=8;i++) v3_str_op(5,100+i,0,0);   /* overflow takes over last slot */
  v3_str_op(3,1,99,'x');                       /* out of range ignored */
  puts("ok"); return 0; }
