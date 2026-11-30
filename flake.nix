{
  inputs.remarkable-sdk.url = "git+https://github.com/cyprienruffino/cyps-remarkable-tools";

  outputs = { remarkable-sdk, ... }: {
    devShells = remarkable-sdk.devShells;
  };
}
