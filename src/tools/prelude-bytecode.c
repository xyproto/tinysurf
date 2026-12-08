#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <quickjs.h>

static char *read_file(const char *path, size_t *len_out)
{
	FILE *f = fopen(path, "rb");
	char *buf;
	long len;

	if (f == NULL) {
		return NULL;
	}
	if (fseek(f, 0, SEEK_END) != 0 || (len = ftell(f)) < 0 ||
	    fseek(f, 0, SEEK_SET) != 0) {
		fclose(f);
		return NULL;
	}
	buf = malloc((size_t)len + 1);
	if (buf == NULL || fread(buf, 1, (size_t)len, f) != (size_t)len) {
		free(buf);
		fclose(f);
		return NULL;
	}
	fclose(f);
	buf[len] = '\0';
	*len_out = (size_t)len;
	return buf;
}

int main(int argc, char **argv)
{
	JSRuntime *rt;
	JSContext *ctx;
	JSValue fn;
	uint8_t *bc;
	size_t src_len, bc_len, i;
	char *src;
	FILE *out;

	if (argc != 3) {
		fprintf(stderr, "usage: %s prelude.js output.inc\n", argv[0]);
		return 1;
	}
	src = read_file(argv[1], &src_len);
	if (src == NULL) {
		fprintf(stderr, "unable to read %s\n", argv[1]);
		return 1;
	}
	rt = JS_NewRuntime();
	ctx = rt != NULL ? JS_NewContext(rt) : NULL;
	if (ctx == NULL) {
		fprintf(stderr, "unable to create a QuickJS context\n");
		return 1;
	}
	fn = JS_Eval(ctx,
		     src,
		     src_len,
		     "prelude.js",
		     JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
	if (JS_IsException(fn)) {
		JSValue exc = JS_GetException(ctx);
		const char *msg = JS_ToCString(ctx, exc);
		fprintf(stderr, "prelude.js: %s\n", msg != NULL ? msg : "?");
		return 1;
	}
	bc = JS_WriteObject(ctx, &bc_len, fn, JS_WRITE_OBJ_BYTECODE);
	if (bc == NULL) {
		fprintf(stderr, "unable to serialise prelude.js\n");
		return 1;
	}
	out = fopen(argv[2], "w");
	if (out == NULL) {
		fprintf(stderr, "unable to write %s\n", argv[2]);
		return 1;
	}
	fprintf(out,
		"static const char prelude_bc_version[] = \"%s\";\n",
		JS_GetVersion());
	fprintf(out, "static const size_t prelude_bc_len = %zu;\n", bc_len);
	fprintf(out, "static const uint8_t prelude_bc[] = {");
	for (i = 0; i < bc_len; i++) {
		fprintf(out, "%s0x%02x,", (i % 16) == 0 ? "\n" : "", bc[i]);
	}
	fprintf(out, "\n0};\n");
	if (fclose(out) != 0) {
		return 1;
	}
	js_free(ctx, bc);
	JS_FreeValue(ctx, fn);
	JS_FreeContext(ctx);
	JS_FreeRuntime(rt);
	free(src);
	return 0;
}
