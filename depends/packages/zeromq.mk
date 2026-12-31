package=zeromq
$(package)_version=4.2.3
$(package)_download_path=https://github.com/zeromq/libzmq/releases/download/v$($(package)_version)/
$(package)_file_name=$(package)-$($(package)_version).tar.gz
$(package)_sha256_hash=8f1e2b2aade4dbfde98d82366d61baef2f62e812530160d2e6d0a5bb24e40bc0
$(package)_patches=0001-fix-build-with-older-mingw64.patch 0002-disable-pthread_set_name_np.patch 0003-fix-overflow-in-size_ready.patch

define $(package)_set_vars
  $(package)_config_opts=--without-docs --disable-shared --without-libsodium --disable-curve --disable-curve-keygen --disable-perf --disable-Werror --disable-drafts
  $(package)_config_opts_linux=--with-pic
  $(package)_cxxflags+=-std=c++11
  # configure finds these out by running programs, which it can't do in a cross
  # build. Without the answers, features such as keep-alive would be missing.
  $(package)_config_env_linux=libzmq_cv_sock_cloexec=yes libzmq_cv_o_cloexec=yes libzmq_cv_efd_cloexec=yes
  $(package)_config_env_linux+=libzmq_cv_so_bindtodevice=yes libzmq_cv_so_keepalive=yes
  $(package)_config_env_linux+=libzmq_cv_tcp_keepcnt=yes libzmq_cv_tcp_keepidle=yes libzmq_cv_tcp_keepintvl=yes
  $(package)_config_env_linux+=libzmq_cv_tcp_keepalive=no libzmq_cv_getrandom=yes
endef

define $(package)_preprocess_cmds
   patch -p1 < $($(package)_patch_dir)/0001-fix-build-with-older-mingw64.patch && \
   patch -p1 < $($(package)_patch_dir)/0002-disable-pthread_set_name_np.patch && \
   patch -p1 < $($(package)_patch_dir)/0003-fix-overflow-in-size_ready.patch && \
   cp -f $(BASEDIR)/config.guess $(BASEDIR)/config.sub config
endef

define $(package)_config_cmds
  $($(package)_autoconf)
endef

define $(package)_build_cmds
  $(MAKE) src/libzmq.la
endef

define $(package)_stage_cmds
  $(MAKE) DESTDIR=$($(package)_staging_dir) install-libLTLIBRARIES install-includeHEADERS install-pkgconfigDATA
endef

define $(package)_postprocess_cmds
  sed -i.old "s/ -lstdc++//" lib/pkgconfig/libzmq.pc && \
  rm -rf bin share lib/*.la
endef
